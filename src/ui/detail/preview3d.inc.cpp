// Included by map_editor_imgui_panel.cpp, inside its unnamed namespace.
// ---- 3D preview ("View in 3D" window, the catalog's selection, the file browser and the bus picker) ----
// A software renderer with a real z-buffer and per-pixel textures (alpha tested), off the UI thread: each viewer has a
// worker that loads its model and draws its views, and a few threads they share split both jobs. The finished picture
// goes into a texture that the frame's own command list fills.
std::mutex g_bus_prev_mu;
BusPreviewFn g_bus_prev_fn;
std::function<ID3D12Device*(std::uint64_t&, std::uint64_t&)> g_p3d_slot_fn;
// rain / dirt overlay textures of a bus (script-driven in the game): left out of the preview
bool bus_wet_or_dirty(const std::string& tl) {
    for (const char* k : {"regen", "rain", "lluvia", "tropfen", "drops", "wet", "dreck", "dirt", "schmutz", "sucio"})
        if (tl.find(k) != std::string::npos) return true;
    return false;
}
std::string p3d_low(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
// How a .bus is coupled: the file behind it ([couple_back]), whether that one is turned round, and its coupling points.
struct BusLink {
    std::string behind;
    bool reversed = false, named = false, has_front = false; // named: it has a [friendlyname]
    float front[3]{}, back[3]{};
};
BusLink bus_link(const std::filesystem::path& bus) {
    BusLink l;
    const auto lines = ::omsi::cfg::read_cfg_lines(bus);
    const auto at = [&](std::size_t i) {
        std::string t = i < lines.size() ? lines[i] : std::string();
        while (!t.empty() && (t.back() == '\r' || t.back() == ' ' || t.back() == '\t')) t.pop_back();
        return t;
    };
    for (std::size_t i = 0; i < lines.size(); ++i) {
        if (lines[i].empty() || lines[i][0] != '[') continue;
        const auto k = p3d_low(at(i));
        if (k == "[friendlyname]") l.named = true;
        else if (k == "[couple_back]") l.behind = at(i + 1), l.reversed = p3d_low(at(i + 2)) == "true";
        else if (k == "[coupling_front]" || k == "[coupling_back]") {
            float* p = k == "[coupling_front]" ? l.front : l.back;
            for (std::size_t q = 0; q < 3; ++q) p[q] = std::strtof(at(i + 1 + q).c_str(), nullptr);
            if (p == l.front) l.has_front = true;
        }
    }
    return l;
}
struct Preview3DItem {
    std::filesystem::path path;
    bool spline = false;
    float dx = 0.f, dy = 0.f, dz = 0.f;
    float yaw = 0.f, pitch = 0.f, bank = 0.f; // object rotation (OMSI degrees)
    float heading = 0.f, length = 20.f, radius = 0.f;
    float g0 = 0.f, g1 = 0.f, c0 = 0.f, c1 = 0.f, dh = 0.f, skew0 = 0.f, skew1 = 0.f;
    bool use_dh = false, mirror = false;
    bool bus = false;            // a .bus: its model.cfg meshes (outside view, primary LOD)
    std::filesystem::path paint; // .bus: the .cti repaint ([CTCTexture] slots), empty = standard
    std::string paint_label;     // .bus: which repaint of that .cti (its [item] name; one file holds many)
};

struct P3DView {
    float yaw = 0.8f, pitch = 0.42f, dist = -1.f; // dist < 0: frame the model
    float panx = 0.f, pany = 0.f, panz = 0.f;
    float aspect = 1.33f;
    float paths = 0.f; // 1 = draw the .sco / .sli paths over the model ("View path"); float: memcmp-safe
    float studio = 0.f; // 1 = for a photograph (vehicle_photo): a longer lens, a light floor and the shadow on it
    int w = 320, h = 240; // the canvas, in pixels
};

// A few threads that take one job at a time together with whoever asks for it, below the UI's priority.
class P3DPool {
public:
    ~P3DPool() {
        {
            std::lock_guard<std::mutex> lk(mu_);
            quit_ = true;
        }
        cv_.notify_all();
        for (auto& t : th_) t.join();
    }
    [[nodiscard]] int width() const { return 1 + helpers(); }
    // fn(0) .. fn(n - 1), in no order; back when all are done
    void run(int n, const std::function<void(int)>& fn) {
        if (n <= 0) return;
        std::lock_guard<std::mutex> one(run_mu_);
        {
            std::lock_guard<std::mutex> lk(mu_);
            next_ = 0;
            if (n > 1) {
                while (static_cast<int>(th_.size()) < helpers()) th_.emplace_back([this] { loop(); });
                fn_ = &fn;
                n_ = n;
                ++gen_;
            }
        }
        if (n > 1) cv_.notify_all();
        work(fn, n);
        std::unique_lock<std::mutex> lk(mu_);
        fn_ = nullptr; // (a thread that wakes up only now finds nothing: it is not waited for)
        idle_.wait(lk, [&] { return busy_ == 0; });
    }

private:
    static int helpers() { return (std::clamp)(static_cast<int>(std::thread::hardware_concurrency()) / 2 - 1, 1, 3); }
    void work(const std::function<void(int)>& fn, int n) {
        for (int i = 0; (i = next_.fetch_add(1)) < n;) {
            try {
                fn(i);
            } catch (...) { // (out of memory: that piece is missing)
            }
        }
    }
    void loop() {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
        std::uint64_t seen = 0;
        std::unique_lock<std::mutex> lk(mu_);
        for (;;) {
            cv_.wait(lk, [&] { return quit_ || gen_ != seen; });
            if (quit_) return;
            seen = gen_;
            if (!fn_) continue;
            const auto* fn = fn_;
            const int n = n_;
            ++busy_;
            lk.unlock();
            work(*fn, n);
            lk.lock();
            if (--busy_ == 0) idle_.notify_all();
        }
    }
    std::mutex run_mu_, mu_;
    std::condition_variable cv_, idle_;
    std::vector<std::thread> th_;
    std::atomic<int> next_{0};
    const std::function<void(int)>* fn_ = nullptr;
    int n_ = 0, busy_ = 0;
    std::uint64_t gen_ = 0;
    bool quit_ = false;
};
P3DPool g_p3d_pool; // (before the viewers: it goes away after their workers)

enum class P3DStage : std::uint8_t { waiting, prepare, meshes, textures };
struct P3DInfo {
    std::uint64_t shown_key = 0; // the items of the newest picture (they may still be loading)
    std::uint64_t done_key = 0;  // the items that are loaded whole
    P3DStage stage = P3DStage::waiting; // what the worker is at, n of m, 0..1 of everything
    int n = 0, m = 0;
    float frac = 0.f;
    int ntris = 0, missing = 0; // missing: mesh files that are not there
    float radius = 1.f;
    bool simple = false; // a bus openOMSI could not open: its files read plainly
};

class Preview3DRenderer {
public:
    static constexpr int kMaxW = 1600, kMaxH = 1200;
    ~Preview3DRenderer() { stop(); }
    // What it is loading is dropped and its thread ends; the next request() starts it again (with a new picture).
    void stop() {
        {
            std::lock_guard<std::mutex> lk(mu_);
            quit_ = true;
        }
        cv_.notify_all();
        if (th_.joinable()) th_.join();
        full_ = false;
    }
    void request(const std::vector<Preview3DItem>& items, const std::filesystem::path& root, std::uint64_t items_key) {
        std::lock_guard<std::mutex> lk(mu_);
        asked_ = clock::now();
        if (items_key != req_key_ || asleep_) {
            req_items_ = items;
            req_root_ = root;
            req_key_ = items_key;
            asleep_ = false;
            cv_.notify_one();
        }
        if (th_.joinable()) return;
        quit_ = false;
        th_ = std::thread([this] { run(); });
    }
    void view(const P3DView& v) {
        std::lock_guard<std::mutex> lk(mu_);
        if (std::memcmp(&v, &req_view_, sizeof(v)) == 0) return;
        req_view_ = v;
        cv_.notify_one();
    }
    // how the loading goes, and the newest finished picture once: true when `px` was given it
    bool fetch(std::vector<std::uint32_t>& px, int& w, int& h, P3DInfo& info) {
        std::lock_guard<std::mutex> lk(mu_);
        info = info_;
        if (build_key_ != req_key_) info.stage = P3DStage::waiting, info.frac = 0.f;
        if (!fresh_) return false;
        fresh_ = false;
        px.swap(res_px_);
        w = res_w_;
        h = res_h_;
        return true;
    }

private:
    using clock = std::chrono::steady_clock;
    struct Level {
        int w = 0, h = 0;
        std::vector<std::uint8_t> px;
    };
    struct Tex {
        std::filesystem::path file, alt; // alt: read when `file` cannot be
        std::vector<Level> lv;           // it and its halves; empty = not loaded (yet)
        bool alpha = false;
        bool used = false, cut = false; // cut: some material takes its alpha for transparency
    };
    struct V {
        float x, y, z, u, v;
    };
    struct T {
        std::uint32_t a, b, c;
        int tex;
        // alpha: 1 = cut out where the texture's alpha is low (sceneries: leaves, fences), 0 = ignore the alpha
        // (a bus body keeps its reflection mask there), 2 = blended over the rest ([matl_alpha] 2: glass, dirt)
        std::uint8_t amode;
        std::uint32_t n; // its normal, 10 bits an axis over 2; 0 = it has none
    };
    struct SV {
        float sx, sy, iz; // on the picture, 1 / depth (0 = behind the eye)
    };
    struct PSeg {
        float a[3], b[3];
        std::uint32_t col;
    };
    // somebody chose another model (or closes the editor): what is being loaded is dropped
    bool cancelled() {
        std::lock_guard<std::mutex> lk(mu_);
        return quit_ || req_key_ != build_key_;
    }
    void stage(P3DStage s, int n, int m, float frac) {
        std::lock_guard<std::mutex> lk(mu_);
        info_.stage = s;
        info_.n = n;
        info_.m = m;
        info_.frac = frac;
    }
    [[nodiscard]] bool due() const { return clock::now() - last_ >= std::chrono::milliseconds(250); }

    // ---- textures: named while the meshes are read, loaded after them
    int tex_slot(const std::filesystem::path& file) {
        const auto [it, fresh] = tex_index_.try_emplace(omsi::path_text(file), static_cast<int>(texs_.size()));
        if (fresh) {
            texs_.emplace_back();
            texs_.back().file = file;
        }
        return it->second;
    }
    int load_tex(const std::filesystem::path& from, const std::string& name, const std::filesystem::path& owner,
                 const std::filesystem::path& root) {
        if (name.empty()) return -1;
        // (every mesh of a bus names the same few: each is looked for on the disk once a folder)
        const std::string key = omsi::path_text(from.parent_path()) + "|" + name;
        if (const auto it = name_index_.find(key); it != name_index_.end()) return it->second;
        auto r = gfx::dx12::resolve_texture_path_day(from, name, root);
        if (!r) r = gfx::dx12::resolve_texture_path_day(owner, name, root);
        const int idx = r ? tex_slot(*r) : -1;
        name_index_.emplace(key, idx);
        return idx;
    }
    static Level half(const Level& a, bool by_alpha) {
        Level b;
        b.w = (std::max)(1, a.w / 2);
        b.h = (std::max)(1, a.h / 2);
        b.px.resize(static_cast<std::size_t>(b.w) * b.h * 4);
        for (int y = 0; y < b.h; ++y) {
            const std::uint8_t* r0 = a.px.data() + static_cast<std::size_t>((std::min)(2 * y, a.h - 1)) * a.w * 4;
            const std::uint8_t* r1 = a.px.data() + static_cast<std::size_t>((std::min)(2 * y + 1, a.h - 1)) * a.w * 4;
            std::uint8_t* o = b.px.data() + static_cast<std::size_t>(y) * b.w * 4;
            for (int x = 0; x < b.w; ++x, o += 4) {
                const int x0 = (std::min)(2 * x, a.w - 1) * 4, x1 = (std::min)(2 * x + 1, a.w - 1) * 4;
                const std::uint8_t* p[4] = {r0 + x0, r0 + x1, r1 + x0, r1 + x1};
                const int al = p[0][3] + p[1][3] + p[2][3] + p[3][3];
                for (int c = 0; c < 3; ++c) {
                    if (by_alpha && al > 0) // (what is behind the leaves would darken their edges)
                        o[c] = static_cast<std::uint8_t>(
                            (p[0][c] * p[0][3] + p[1][c] * p[1][3] + p[2][c] * p[2][3] + p[3][c] * p[3][3]) / al);
                    else
                        o[c] = static_cast<std::uint8_t>((p[0][c] + p[1][c] + p[2][c] + p[3][c] + 2) / 4);
                }
                o[3] = static_cast<std::uint8_t>((al + 2) / 4);
            }
        }
        return b;
    }
    static void decode(Tex& t) {
        for (const auto* p : {&t.file, &t.alt}) {
            if (p->empty()) continue;
            auto img = gfx::dx12::load_image_cpu_rgba(*p);
            if (!img || img->width == 0 || img->height == 0 ||
                img->rgba.size() < static_cast<std::size_t>(img->width) * img->height * 4)
                continue;
            Level l;
            l.w = static_cast<int>(img->width);
            l.h = static_cast<int>(img->height);
            l.px = std::move(img->rgba);
            for (std::size_t i = 3; i < l.px.size(); i += 4 * 37)
                if (l.px[i] < 200) {
                    t.alpha = true;
                    break;
                }
            std::vector<Level> lv;
            lv.push_back(std::move(l));
            while ((std::max)(lv.back().w, lv.back().h) > 4) {
                lv.push_back(half(lv.back(), t.cut && t.alpha));
                if (lv.size() == 2 && (std::max)(lv[0].w, lv[0].h) > 2048) lv.erase(lv.begin()); // (4096: 64 MB each)
            }
            t.lv = std::move(lv);
            return;
        }
    }

    // ---- the model
    void add_tri(std::uint32_t a, std::uint32_t b, std::uint32_t c, int tex, std::uint8_t amode = 1) {
        const V &A = verts_[a], &B = verts_[b], &C = verts_[c];
        const float e1x = B.x - A.x, e1y = B.y - A.y, e1z = B.z - A.z, e2x = C.x - A.x, e2y = C.y - A.y, e2z = C.z - A.z;
        const float nx = e1y * e2z - e1z * e2y, ny = e1z * e2x - e1x * e2z, nz = e1x * e2y - e1y * e2x;
        const float nl = std::sqrt(nx * nx + ny * ny + nz * nz);
        if (!std::isfinite(nl)) return;
        std::uint32_t n = 0;
        if (nl > 1e-12f) {
            const auto q = [nl](float v) { return static_cast<std::uint32_t>(v / nl * 511.f + 512.f) & 1023u; };
            n = 1u | (q(nx) << 2) | (q(ny) << 12) | (q(nz) << 22);
        }
        tris_.push_back({a, b, c, tex, amode, n});
    }
    // The bus out of its own files, for when openOMSI cannot open it: the outside meshes of its model.cfg (primary LOD)
    // with the .cti repaint, and the parts coupled behind it, in line.
    static void bus_plain(const Preview3DItem& it, const std::filesystem::path& root, std::vector<BusPreviewMesh>& pm) {
        std::filesystem::path bus = it.path;
        DirectX::XMMATRIX at = DirectX::XMMatrixIdentity();
        bool last = false;
        for (int part = 0; part < 8; ++part) {
            const auto doc = ::omsi::bus::load_bus(bus);
            if (!doc) return;
            const auto model = ::omsi::model_cfg::load_model_cfg(::omsi::bus::resolve_model_cfg_path(*doc));
            const auto* lod = model ? ::omsi::model_cfg::primary_lod(*model) : nullptr;
            if (lod) {
                std::vector<std::pair<std::string, std::filesystem::path>> paint; // default texture -> repaint file
                const auto cti = it.paint.empty() ? std::nullopt : ::omsi::cti::load_cti(it.paint);
                if (cti)
                    for (const auto& ci : cti->items) {
                        if (ci.texture_file.empty() || !(it.paint_label.empty() || ci.label == it.paint_label)) continue;
                        // the repaint files sit next to the .cti (Texture\<pack>\)
                        std::error_code ec;
                        auto file = it.paint.parent_path() / ::omsi::text_path(ci.texture_file);
                        if (!std::filesystem::exists(file, ec))
                            for (const wchar_t* ext : {L".dds", L".png", L".bmp", L".tga", L".jpg"}) {
                                auto q = file;
                                q.replace_extension(ext);
                                if (!std::filesystem::exists(q, ec)) continue;
                                file = q;
                                break;
                            }
                        if (!std::filesystem::exists(file, ec))
                            if (const auto r = gfx::dx12::resolve_texture_path_day(it.paint, ci.texture_file, root)) file = *r;
                        for (const auto& ct : model->ctc_textures)
                            if (p3d_low(ct.var) == p3d_low(ci.texture_var))
                                paint.emplace_back(p3d_low(omsi::path_utf8(::omsi::text_path(ct.file).filename())), file);
                    }
                DirectX::XMFLOAT4X4 wf{};
                DirectX::XMStoreFloat4x4(&wf, at);
                for (const auto& me : lod->meshes) {
                    if (me.mesh_file.empty()) continue;
                    if (me.visible_var && me.visible_default != 0) continue; // [visible]: the vars start at 0
                    BusPreviewMesh m;
                    m.o3d = model->cfg_path.parent_path() / ::omsi::text_path(me.mesh_file);
                    std::memcpy(m.world, &wf, sizeof(m.world));
                    m.cfg = me;
                    m.paint = paint;
                    pm.push_back(std::move(m));
                }
            }
            const auto l = bus_link(bus);
            if (l.behind.empty() || last) return;
            const auto next = bus.parent_path() / ::omsi::text_path(l.behind);
            const auto nl = bus_link(next);
            const float* in = l.reversed ? nl.back : nl.front;
            at = DirectX::XMMatrixTranslation(-in[0], -in[1], -in[2]) *
                 DirectX::XMMatrixRotationZ(l.reversed ? DirectX::XM_PI : 0.f) *
                 DirectX::XMMatrixTranslation(l.back[0], l.back[1], l.back[2]) * at;
            bus = next;
            last = l.reversed; // (what follows a part turned round hangs from its other end: left out)
        }
    }
    // a bus as openOMSI builds it (scripts, coupled sections, shown meshes, paint), else out of its files
    bool add_bus(const Preview3DItem& it, const std::filesystem::path& root, std::size_t max_tris) {
        stage(P3DStage::prepare, 0, 0, 0.f);
        BusPreviewFn fn;
        {
            std::lock_guard<std::mutex> lk(g_bus_prev_mu);
            fn = g_bus_prev_fn;
        }
        std::vector<BusPreviewMesh> pm;
        bool got = false;
        try {
            got = fn && fn(it.path, it.paint, it.paint_label, pm, [this](float f) {
                stage(P3DStage::prepare, 0, 0, 0.3f * f);
                return !cancelled();
            }) && !pm.empty();
        } catch (...) {
            got = false;
        }
        if (cancelled()) return false;
        if (!got) {
            pm.clear();
            bus_plain(it, root, pm);
            simple_ = !pm.empty();
        }
        const bool log = std::getenv("FEDITOR_BUSPREV_LOG") != nullptr;
        const int m = static_cast<int>(pm.size());
        for (int k = 0; k < m; ++k) {
            const auto& b = pm[static_cast<std::size_t>(k)];
            if (cancelled()) return false;
            stage(P3DStage::meshes, k + 1, m, 0.3f + 0.3f * static_cast<float>(k) / static_cast<float>(m));
            if (tris_.size() >= max_tris) break;
            if (b.cfg.is_shadow_mesh) continue;
            if (b.cfg.viewpoint != 0 && (b.cfg.viewpoint & 1) == 0) continue; // cab / saloon-only, AI-only
            const auto mapped = o3d::load_mapped_shared(b.o3d);
            if (!mapped || !mapped->valid()) {
                std::error_code ec;
                if (!std::filesystem::exists(b.o3d, ec)) ++missing_;
                continue;
            }
            const auto& mesh = mapped->mesh();
            auto mv = o3d::decrypt_o3d_vertices(mesh);
            for (auto& vx : mv) vx = o3d::transform_vertex_to_omsi_world(vx, mesh);
            const auto mats = o3d::parse_materials_from_section(mesh.materials_raw, mesh.material_count);
            std::vector<int> mt;
            std::vector<std::uint8_t> ma;
            for (std::size_t mi = 0; mi < mats.size(); ++mi) {
                const auto& mm = mats[mi];
                // OMSI: the alpha channel is transparency only with [matl_alpha] (1 cut out, 2 blended)
                std::uint8_t am = 0;
                if (const auto* cm = ::omsi::model_cfg::resolve_material_for_o3d_slot(b.cfg, static_cast<int>(mi), mm.texture))
                    am = cm->alpha_mode == ::omsi::model_cfg::MatlAlphaMode::alpha_blend
                             ? 2
                             : (cm->alpha_mode == ::omsi::model_cfg::MatlAlphaMode::alpha_test ? 1 : 0);
                const auto tl = p3d_low(omsi::path_utf8(::omsi::text_path(mm.texture).filename()));
                if (am == 2 && bus_wet_or_dirty(tl)) am = 3; // (they would only speckle the preview)
                ma.push_back(am);
                int tx = load_tex(b.o3d, mm.texture, it.path, root);
                for (const auto& [def, file] : b.paint)
                    if (def == tl) {
                        std::error_code ec;
                        if (std::filesystem::exists(file, ec)) {
                            const int px = tex_slot(file);
                            if (tx >= 0 && tx != px) texs_[static_cast<std::size_t>(px)].alt = texs_[static_cast<std::size_t>(tx)].file;
                            tx = px;
                        }
                        break;
                    }
                mt.push_back(tx);
                if (log)
                    omsi::log::info("[busprev-tex] " + omsi::path_utf8(b.o3d.filename()) + " mat" + std::to_string(mi) + " " + mm.texture +
                                    " -> " + std::to_string(tx) + " am=" + std::to_string(am) +
                                    " cfg_mats=" + std::to_string(b.cfg.materials.size()));
            }
            const DirectX::XMMATRIX W = DirectX::XMMATRIX(b.world);
            // which way round its triangles are is kept as the scene has it: the far side of a body is left out
            const bool flip = o3d::o3d_draw_matrix_flips_winding(mesh) !=
                              (DirectX::XMVectorGetX(DirectX::XMMatrixDeterminant(W)) < 0.f);
            const std::uint32_t base = static_cast<std::uint32_t>(verts_.size());
            starts_.push_back(base);
            for (const auto& vx : mv) {
                DirectX::XMFLOAT3 w{};
                DirectX::XMStoreFloat3(&w, DirectX::XMVector3TransformCoord(
                                               DirectX::XMVectorSet(vx.position[0], vx.position[1], vx.position[2], 1.f), W));
                verts_.push_back({w.x, w.y, w.z, vx.uv[0], vx.uv[1]});
            }
            const auto tri = [&](std::uint32_t a, std::uint32_t c1, std::uint32_t c2, std::uint32_t mat) {
                if (a >= mv.size() || c1 >= mv.size() || c2 >= mv.size()) return;
                if (mat < ma.size() && ma[mat] == 3) return;
                if (flip) std::swap(c1, c2);
                add_tri(base + a, base + c1, base + c2, mat < mt.size() ? mt[mat] : -1,
                        static_cast<std::uint8_t>(mat < ma.size() ? ma[mat] : 0));
            };
            if (mesh.long_triangle_indices) {
                for (const auto& tr : mesh.triangle_u32_span()) tri(tr.i0, tr.i1, tr.i2, tr.material);
            } else {
                for (const auto& tr : mesh.triangle_u16_span()) tri(tr.i0, tr.i1, tr.i2, tr.material);
            }
            // (nothing on the screen yet: the bus is seen growing)
            if (!had_picture_ && due() && !tris_.empty()) {
                bounds();
                picture(false);
            }
        }
        return true;
    }
    void add_spline(const Preview3DItem& it, const std::filesystem::path& root) {
        const auto def = spline::load_sli(it.path);
        if (!def) return;
        map::SplineInst sp{};
        sp.sli_path = it.path;
        sp.position.x = it.dx;
        sp.position.y = it.dy;
        sp.position.z = it.dz;
        sp.heading_deg = it.heading;
        sp.length = (std::max)(0.5f, it.length);
        sp.radius = it.radius;
        sp.start_grad = it.g0;
        sp.end_grad = it.g1;
        sp.cant_start = it.c0;
        sp.cant_end = it.c1;
        sp.skew_start = it.skew0;
        sp.skew_end = it.skew1;
        sp.mirror = it.mirror;
        sp.use_delta_height = sp.is_spline_h = it.use_dh;
        sp.delta_height = it.use_dh ? it.dh : 0.f;
        for (const auto& pth : def->paths) {
            // the .sli paths along the spline (lateral / height as the game puts them)
            const int n = (std::max)(6, static_cast<int>(sp.length / 1.5f));
            std::vector<std::array<float, 3>> pts;
            for (int k = 0; k <= n; ++k) {
                const float t = sp.length * static_cast<float>(k) / static_cast<float>(n);
                const auto e = spline::evaluate_spline(sp, t, pth.lateral, pth.height);
                pts.push_back({e.x, e.y, e.z + 0.12f});
            }
            add_path(pts, pth.typ, pth.direction);
        }
        const auto meshes = spline::build_spline_meshes(sp, *def, root, 0.f);
        for (const auto& m : meshes) {
            const int tex = m.texture_path.empty() ? -1 : load_tex(it.path, omsi::path_utf8(m.texture_path), it.path, root);
            const std::uint32_t base = static_cast<std::uint32_t>(verts_.size());
            for (const auto& vx : m.vertices)
                verts_.push_back({vx.position[0], vx.position[1], vx.position[2], vx.uv[0], vx.uv[1]});
            for (std::size_t k = 0; k + 2 < m.indices.size(); k += 3)
                add_tri(base + m.indices[k], base + m.indices[k + 1], base + m.indices[k + 2], tex);
        }
    }
    void add_sco(const Preview3DItem& it, const std::filesystem::path& root) {
        const auto* def = ::omsi::sco::load_sco(it.path);
        if (!def) return;
        const DirectX::XMMATRIX R = DirectX::XMMatrixRotationY(-it.bank * 0.0174532925f) *
                                    DirectX::XMMatrixRotationX(-it.pitch * 0.0174532925f) *
                                    DirectX::XMMatrixRotationZ(-it.yaw * 0.0174532925f);
        auto put = [&](float x, float y, float z, float u, float v) {
            DirectX::XMFLOAT3 w{};
            DirectX::XMStoreFloat3(&w, DirectX::XMVector3Transform(DirectX::XMVectorSet(x, y, z, 1.f), R));
            verts_.push_back({w.x + it.dx, w.y + it.dy, w.z + it.dz, u, v});
        };
        for (const auto& pth : def->paths) {
            // the .sco paths (arcs in object space), turned and moved like the meshes
            map::SplineInst mini = ::omsi::sco::sco_path_to_spline_inst(pth);
            mini.length = (std::max)(0.05f, std::abs(pth.length));
            const int n = (std::max)(4, static_cast<int>(mini.length / 1.f));
            std::vector<std::array<float, 3>> pts;
            for (int k = 0; k <= n; ++k) {
                const auto e = spline::evaluate_spline(mini, mini.length * static_cast<float>(k) / static_cast<float>(n));
                DirectX::XMFLOAT3 w{};
                DirectX::XMStoreFloat3(&w, DirectX::XMVector3Transform(DirectX::XMVectorSet(e.x, e.y, e.z, 1.f), R));
                pts.push_back({w.x + it.dx, w.y + it.dy, w.z + it.dz + 0.12f});
            }
            add_path(pts, pth.type, pth.direction);
        }
        if (def->tree.valid && !def->tree.texture.empty()) {
            // a [tree] is its picture; the mesh beside it is only the box to pick it by: two sheets, crossed
            const auto mid = [](float lo, float hi, float other) { return lo > 0.f && hi > 0.f ? 0.5f * (lo + hi) : other; };
            const float h = mid(def->tree.height_min, def->tree.height_max, (std::max)(0.5f, def->tree.height));
            const float w = 0.5f * h * mid(def->tree.ratio_min, def->tree.ratio_max, def->tree.ratio > 0.f ? def->tree.ratio : 0.85f);
            const int tex = load_tex(it.path, def->tree.texture, it.path, root);
            if (tex >= 0) {
                for (int k = 0; k < 2; ++k) {
                    const float ax = k ? 0.f : w, ay = k ? w : 0.f;
                    const std::uint32_t b0 = static_cast<std::uint32_t>(verts_.size());
                    put(-ax, -ay, 0.f, 0.f, 0.9999f);
                    put(ax, ay, 0.f, 0.9999f, 0.9999f);
                    put(ax, ay, h, 0.9999f, 0.f);
                    put(-ax, -ay, h, 0.f, 0.f);
                    add_tri(b0, b0 + 1, b0 + 2, tex);
                    add_tri(b0, b0 + 2, b0 + 3, tex);
                }
                return;
            }
        }
        int best_lod = 1 << 30;
        for (const auto& m : def->meshes)
            if (!m.mesh_file.empty()) best_lod = (std::min)(best_lod, m.lod_index);
        for (const auto& m : def->meshes) {
            if (m.mesh_file.empty() || m.lod_index != best_lod) continue;
            const auto stem = m.mesh_file.stem().wstring();
            if (_wcsicmp(stem.c_str(), L"empty") == 0 || _wcsicmp(stem.c_str(), L"empty_lod") == 0) continue;
            if (m.is_o3d) {
                const auto mapped = o3d::load_mapped_shared(m.mesh_file);
                if (!mapped || !mapped->valid()) continue;
                const auto& mesh = mapped->mesh();
                auto mv = o3d::decrypt_o3d_vertices(mesh);
                for (auto& vx : mv) vx = o3d::transform_vertex_to_omsi_world(vx, mesh);
                const auto mats = o3d::parse_materials_from_section(mesh.materials_raw, mesh.material_count);
                std::vector<int> mt;
                for (const auto& mm : mats) mt.push_back(load_tex(m.mesh_file, mm.texture, it.path, root));
                const std::uint32_t base = static_cast<std::uint32_t>(verts_.size());
                for (const auto& vx : mv) put(vx.position[0], vx.position[1], vx.position[2], vx.uv[0], vx.uv[1]);
                auto tri = [&](std::uint32_t a, std::uint32_t b, std::uint32_t c, std::uint32_t mat) {
                    if (a >= mv.size() || b >= mv.size() || c >= mv.size()) return;
                    add_tri(base + a, base + b, base + c, mat < mt.size() ? mt[mat] : -1);
                };
                if (mesh.long_triangle_indices) {
                    for (const auto& tr : mesh.triangle_u32_span()) tri(tr.i0, tr.i1, tr.i2, tr.material);
                } else {
                    for (const auto& tr : mesh.triangle_u16_span()) tri(tr.i0, tr.i1, tr.i2, tr.material);
                }
            } else {
                std::filesystem::path x_path = m.mesh_file;
                auto xf = xfile::load_x_file(x_path);
                if (!xf || xf->parts.empty()) {
                    const auto base = it.path.parent_path();
                    for (const auto& cand : {base / "model" / x_path.filename(), base / x_path.filename(),
                                             root / "Sceneryobjects" / "Generic" / "model" / x_path.filename()}) {
                        std::error_code xec;
                        if (!std::filesystem::exists(cand, xec)) continue;
                        xf = xfile::load_x_file(cand);
                        if (xf && !xf->parts.empty()) {
                            x_path = cand;
                            break;
                        }
                    }
                }
                if (!xf) continue;
                for (const auto& part : xf->parts) {
                    const int tex = load_tex(x_path, part.texture_filename, it.path, root);
                    const std::uint32_t base = static_cast<std::uint32_t>(verts_.size());
                    for (const auto& vx : part.vertices) put(vx.position[0], vx.position[1], vx.position[2], vx.uv[0], vx.uv[1]);
                    for (std::size_t k = 0; k + 2 < part.indices.size(); k += 3)
                        add_tri(base + part.indices[k], base + part.indices[k + 1], base + part.indices[k + 2], tex);
                }
            }
        }
    }
    // a path = its polyline + a direction chevron (cars amber, people green, rails blue)
    void add_path(const std::vector<std::array<float, 3>>& pts, int type, int dir) {
        if (pts.size() < 2) return;
        const std::uint32_t col = type == 1 ? 0xFF78DC78u : (type == 2 ? 0xFFFFBE5Au : 0xFF3CBEFFu); // ABGR
        for (std::size_t k = 0; k + 1 < pts.size(); ++k)
            psegs_.push_back({{pts[k][0], pts[k][1], pts[k][2]}, {pts[k + 1][0], pts[k + 1][1], pts[k + 1][2]}, col});
        auto chevron = [&](std::size_t k, bool fwd) {
            const auto& a = pts[k];
            const auto& b = pts[k + 1];
            float dx = b[0] - a[0], dy = b[1] - a[1];
            const float l = std::hypot(dx, dy);
            if (l < 1e-4f) return;
            dx /= l;
            dy /= l;
            if (!fwd) {
                dx = -dx;
                dy = -dy;
            }
            const float s = 0.9f;
            const float tip[3] = {(a[0] + b[0]) * 0.5f, (a[1] + b[1]) * 0.5f, (a[2] + b[2]) * 0.5f};
            for (const float side : {1.f, -1.f}) {
                const float bx = tip[0] - dx * s + (-dy) * s * 0.6f * side;
                const float by = tip[1] - dy * s + dx * s * 0.6f * side;
                psegs_.push_back({{tip[0], tip[1], tip[2]}, {bx, by, tip[2]}, col});
            }
        };
        const std::size_t mid = (pts.size() - 1) / 2;
        if (dir != 1) chevron(mid, true);
        if (dir == 1 || dir == 2) chevron(mid, false);
    }
    void bounds() {
        float mn[3] = {1e30f, 1e30f, 1e30f}, mx[3] = {-1e30f, -1e30f, -1e30f};
        for (const auto& q : verts_) {
            mn[0] = (std::min)(mn[0], q.x);
            mn[1] = (std::min)(mn[1], q.y);
            mn[2] = (std::min)(mn[2], q.z);
            mx[0] = (std::max)(mx[0], q.x);
            mx[1] = (std::max)(mx[1], q.y);
            mx[2] = (std::max)(mx[2], q.z);
        }
        if (verts_.empty()) {
            mn[0] = mn[1] = mn[2] = -1.f;
            mx[0] = mx[1] = mx[2] = 1.f;
        }
        c_[0] = (mn[0] + mx[0]) * 0.5f;
        c_[1] = (mn[1] + mx[1]) * 0.5f;
        c_[2] = (mn[2] + mx[2]) * 0.5f;
        rad_ = (std::max)(0.3f, 0.5f * std::sqrt((mx[0] - mn[0]) * (mx[0] - mn[0]) + (mx[1] - mn[1]) * (mx[1] - mn[1]) +
                                                  (mx[2] - mn[2]) * (mx[2] - mn[2])));
    }
    // A second copy of a heavy model, for a computer that cannot turn the full one in time: the vertices of a mesh closer
    // to each other than a fraction of a pixel (with the whole model in view) are put together. A third to a half of the
    // triangles go; its light stays the full one's.
    void lighten() {
        lcell_ = rad_ / 500.f;
        struct Key {
            std::int32_t q[6];
        };
        std::size_t cap = 1;
        while (cap < verts_.size() * 2) cap <<= 1;
        struct Table {
            std::vector<std::uint32_t> at;
            std::vector<Key> keys;
            // the number of a key, in the order they came; fresh: it is a new one
            std::uint32_t find(const Key& k, bool& fresh) {
                std::uint64_t h = 1469598103934665603ull;
                for (const auto x : k.q) {
                    h = (h ^ static_cast<std::uint32_t>(x)) * 1099511628211ull;
                    h ^= h >> 29;
                }
                std::size_t p = static_cast<std::size_t>(h) & (at.size() - 1);
                while (at[p] != ~0u && std::memcmp(&keys[at[p]], &k, sizeof(k)) != 0) p = (p + 1) & (at.size() - 1);
                fresh = at[p] == ~0u;
                if (fresh) {
                    at[p] = static_cast<std::uint32_t>(keys.size());
                    keys.push_back(k);
                }
                return at[p];
            }
        };
        Table places, points; // where; and with which place on the texture (a seam in it must not open one in the body)
        places.at.assign(cap, ~0u);
        points.at.assign(cap, ~0u);
        std::vector<std::uint32_t> to(verts_.size()), first; // first: the vertex each place is at
        const float s = 1.f / lcell_;
        std::size_t mesh = 0;
        for (std::size_t i = 0; i < verts_.size(); ++i) {
            while (mesh < starts_.size() && starts_[mesh] <= i) ++mesh;
            const V& v = verts_[i];
            const auto q = [](float x) { return static_cast<std::int32_t>(std::floor(x + 0.5f)); };
            Key k{{q((v.x - c_[0]) * s), q((v.y - c_[1]) * s), q((v.z - c_[2]) * s), static_cast<std::int32_t>(mesh), 0, 0}};
            bool fresh = false;
            const std::uint32_t place = places.find(k, fresh);
            if (fresh) first.push_back(static_cast<std::uint32_t>(i));
            k.q[4] = q(v.u * 256.f);
            k.q[5] = q(v.v * 256.f);
            to[i] = points.find(k, fresh);
            if (!fresh) continue;
            const V& w = verts_[first[place]];
            lverts_.push_back({w.x, w.y, w.z, v.u, v.v});
        }
        for (const auto& t : tris_) {
            const std::uint32_t a = to[t.a], b = to[t.b], c = to[t.c];
            if (a != b && b != c && a != c) ltris_.push_back({a, b, c, t.tex, t.amode, t.n});
        }
        if (ltris_.size() * 10 > tris_.size() * 8) { // (not worth it)
            lverts_.clear();
            ltris_.clear();
        }
    }
    void clear_model() { // (its memory too: a bus can hold hundreds of MB of textures)
        std::vector<V>().swap(verts_);
        std::vector<V>().swap(lverts_);
        std::vector<T>().swap(tris_);
        std::vector<T>().swap(ltris_);
        std::vector<Tex>().swap(texs_);
        starts_.clear();
        psegs_.clear();
        tex_index_.clear();
        name_index_.clear();
        missing_ = 0;
        simple_ = false;
        cull_ = false;
    }
    // false: cancelled half way
    bool build(const std::vector<Preview3DItem>& items, const std::filesystem::path& root) {
        const bool bus = !items.empty() && items.front().bus;
        const std::size_t max_tris = bus ? 2500000 : 200000; // a detailed bus has 1M+ triangles
        cull_ = bus;
        const int n_items = static_cast<int>(items.size());
        for (int k = 0; k < n_items && tris_.size() < max_tris; ++k) {
            const auto& it = items[static_cast<std::size_t>(k)];
            if (cancelled()) return false;
            if (it.bus) {
                if (!add_bus(it, root, max_tris)) return false;
                continue;
            }
            stage(P3DStage::meshes, k + 1, n_items, 0.6f * static_cast<float>(k) / static_cast<float>(n_items));
            if (it.spline) add_spline(it, root);
            else add_sco(it, root);
        }
        bounds();
        if (tris_.size() > 400000) lighten();
        std::vector<int> todo;
        for (const auto& t : tris_) {
            if (t.tex < 0) continue;
            auto& x = texs_[static_cast<std::size_t>(t.tex)];
            if (t.amode != 0) x.cut = true;
            if (x.used) continue;
            x.used = true;
            todo.push_back(t.tex);
        }
        // the shape is complete: it is shown at once, the textures come on it as they are read
        const int m = static_cast<int>(todo.size()), step = g_p3d_pool.width() * 2;
        for (int i = 0; i < m; i += step) {
            if (cancelled()) return false;
            stage(P3DStage::textures, i, m, 0.6f + 0.4f * static_cast<float>(i) / static_cast<float>(m));
            if (due()) picture(false);
            g_p3d_pool.run((std::min)(step, m - i), [&](int j) { decode(texs_[static_cast<std::size_t>(todo[static_cast<std::size_t>(i + j)])]); });
        }
        return !cancelled();
    }
    void load() {
        std::vector<Preview3DItem> items;
        std::filesystem::path root;
        {
            std::unique_lock<std::mutex> lk(mu_);
            // (going down the list: only the bus it stops at is loaded)
            for (std::uint64_t k = ~0ull; k != req_key_ && !quit_;) {
                k = req_key_;
                if (!req_items_.empty() && req_items_.front().bus)
                    cv_.wait_for(lk, std::chrono::milliseconds(120), [&] { return quit_ || req_key_ != k; });
            }
            if (quit_) return;
            items = req_items_;
            root = req_root_;
            build_key_ = req_key_;
            built_key_ = ~0ull;
            info_.done_key = 0; // (going back to the last one loads it again)
            info_.stage = P3DStage::waiting;
            info_.n = info_.m = 0;
            info_.frac = 0.f;
            had_picture_ = info_.shown_key != 0;
        }
        clear_model();
        last_ = clock::now();
        try {
            if (!build(items, root)) return;
        } catch (...) {
            clear_model(); // (the viewer says that it could not be loaded)
            bounds();
            if (cancelled()) return;
        }
        built_key_ = build_key_;
        slow_ = calm_ = 0;
        picture(false);
        std::lock_guard<std::mutex> lk(mu_);
        info_.done_key = build_key_;
    }

    // ---- the picture
    static float fract(float u) {
        u -= static_cast<float>(static_cast<int>(u));
        return u < 0.f ? u + 1.f : u;
    }
    // the pixels whose centre may be inside a triangle; false: none
    static bool box(const SV& A, const SV& B, const SV& C, int W, int H, int& x0, int& x1, int& y0, int& y1) {
        const auto lo = [](float a, float b, float c, int n) {
            return static_cast<int>((std::min)((std::max)((std::min)(a, (std::min)(b, c)), 0.f), static_cast<float>(n)) + 0.5f);
        };
        const auto hi = [](float a, float b, float c, int n) {
            return static_cast<int>((std::max)((std::min)((std::max)(a, (std::max)(b, c)), static_cast<float>(n)), -1.f) + 0.5f) - 1;
        };
        x0 = lo(A.sx, B.sx, C.sx, W);
        x1 = hi(A.sx, B.sx, C.sx, W);
        y0 = lo(A.sy, B.sy, C.sy, H);
        y1 = hi(A.sy, B.sy, C.sy, H);
        return x0 <= x1 && y0 <= y1;
    }
    // one triangle, on the rows by0 .. by1
    void fill(const T& t, const std::vector<V>& vs, const float* light, std::uint32_t* px, int W, int H, int by0, int by1) {
        const SV &A = sv_[t.a], &B = sv_[t.b], &C = sv_[t.c];
        const V &va = vs[t.a], &vb = vs[t.b], &vc = vs[t.c];
        int x0, x1, y0, y1;
        if (!box(A, B, C, W, H, x0, x1, y0, y1)) return;
        y0 = (std::max)(y0, by0);
        y1 = (std::min)(y1, by1);
        const float area = (B.sx - A.sx) * (C.sy - A.sy) - (C.sx - A.sx) * (B.sy - A.sy);
        const Level* lv = nullptr;
        bool cut = false;
        if (t.tex >= 0 && !texs_[static_cast<std::size_t>(t.tex)].lv.empty()) {
            const Tex& tex = texs_[static_cast<std::size_t>(t.tex)];
            // the level that gives a pixel one to four texels where the triangle is closest to the eye
            const float near_iz = (std::max)(A.iz, (std::max)(B.iz, C.iz));
            const float uv = std::fabs((vb.u - va.u) * (vc.v - va.v) - (vc.u - va.u) * (vb.v - va.v));
            const float r = uv * static_cast<float>(tex.lv[0].w) * static_cast<float>(tex.lv[0].h) / std::fabs(area) *
                            (A.iz * B.iz * C.iz) / (near_iz * near_iz * near_iz);
            int e = 0;
            if (r > 1.f && r < 1e12f) (void)std::frexp(r, &e);
            lv = &tex.lv[(std::min)(tex.lv.size() - 1, static_cast<std::size_t>((std::max)(0, e - 1) / 2))];
            cut = t.amode == 1 && tex.alpha;
        }
        if (!lv && t.amode == 2) return;
        float shade = 0.8f;
        if (t.n) {
            const auto ax = [&](int s) { return (static_cast<float>((t.n >> s) & 1023u) - 512.f) / 511.f; };
            shade = 0.42f + 0.58f * (std::min)(1.f, std::fabs(ax(2) * light[0] + ax(12) * light[1] + ax(22) * light[2]));
        }
        const int sh = static_cast<int>(shade * 256.f);
        const float inv = 1.f / area, eps = -1e-5f;
        // the weights of A and B, 1 / depth, u and v over depth: all of them planes over the picture
        const float w0x = (B.sy - C.sy) * inv, w1x = (C.sy - A.sy) * inv, w2x = -(w0x + w1x);
        const float zac = A.iz - C.iz, zbc = B.iz - C.iz;
        const float uc = vc.u * C.iz, uac = va.u * A.iz - uc, ubc = vb.u * B.iz - uc;
        const float tc = vc.v * C.iz, tac = va.v * A.iz - tc, tbc = vb.v * B.iz - tc;
        const float fx = static_cast<float>(x0) + 0.5f;
        const int n = x1 - x0;
        for (int y = y0; y <= y1; ++y) {
            const float py = static_cast<float>(y) + 0.5f;
            const float w0r = ((B.sx - fx) * (C.sy - py) - (C.sx - fx) * (B.sy - py)) * inv;
            const float w1r = ((C.sx - fx) * (A.sy - py) - (A.sx - fx) * (C.sy - py)) * inv;
            int k0 = 0, k1 = n;
            if (n > 7) { // the part of the row inside its three edges (a pixel more on each side: each is tested below)
                float lo = 0.f, hi = static_cast<float>(n);
                const auto edge = [&](float c, float d) {
                    if (d > 1e-12f) lo = (std::max)(lo, -c / d - 1.f);
                    else if (d < -1e-12f) hi = (std::min)(hi, -c / d + 1.f);
                    else if (c < eps) hi = -1.f;
                };
                edge(w0r, w0x);
                edge(w1r, w1x);
                edge(1.f - w0r - w1r, w2x);
                if (!(lo <= hi)) continue;
                k0 = static_cast<int>(lo);
                k1 = static_cast<int>(hi);
            }
            const std::size_t row = static_cast<std::size_t>(y) * W + x0;
            std::uint32_t* prow = px + row;
            float* zrow = zb_.data() + row;
            for (int k = k0; k <= k1; ++k) {
                const float w0 = w0r + static_cast<float>(k) * w0x, w1 = w1r + static_cast<float>(k) * w1x;
                if (w0 < eps || w1 < eps || 1.f - w0 - w1 < eps) continue;
                const float iz = C.iz + w0 * zac + w1 * zbc;
                if (!(iz > zrow[k])) continue;
                int r = 175, g = 175, b = 175;
                if (lv) {
                    const float z = 1.f / iz;
                    const int tx = static_cast<int>(fract((uc + w0 * uac + w1 * ubc) * z) * static_cast<float>(lv->w));
                    const int ty = static_cast<int>(fract((tc + w0 * tac + w1 * tbc) * z) * static_cast<float>(lv->h));
                    // (clamped below too: a broken u or v turns up as the lowest int)
                    const std::uint8_t* p = lv->px.data() + (static_cast<std::size_t>((std::clamp)(ty, 0, lv->h - 1)) * lv->w +
                                                             (std::clamp)(tx, 0, lv->w - 1)) * 4;
                    if (cut && p[3] < 110) continue; // alpha tested (leaves, fences)
                    r = p[0];
                    g = p[1];
                    b = p[2];
                    if (t.amode == 2) {
                        // blended: mixed with what is already there, depth untouched
                        const int a = p[3];
                        if (a < 4) continue;
                        const std::uint32_t o = prow[k];
                        r = (((r * sh) >> 8) * a + static_cast<int>(o & 0xFFu) * (255 - a)) / 255;
                        g = (((g * sh) >> 8) * a + static_cast<int>((o >> 8) & 0xFFu) * (255 - a)) / 255;
                        b = (((b * sh) >> 8) * a + static_cast<int>((o >> 16) & 0xFFu) * (255 - a)) / 255;
                        prow[k] = 0xFF000000u | (static_cast<std::uint32_t>(b) << 16) | (static_cast<std::uint32_t>(g) << 8) |
                                  static_cast<std::uint32_t>(r);
                        continue;
                    }
                }
                zrow[k] = iz;
                prow[k] = 0xFF000000u | (static_cast<std::uint32_t>((b * sh) >> 8) << 16) |
                          (static_cast<std::uint32_t>((g * sh) >> 8) << 8) | static_cast<std::uint32_t>((r * sh) >> 8);
            }
        }
    }
    void render(const P3DView& vw, int W, int H, float scale, bool lighter) {
        const float dist = vw.dist > 0.f ? vw.dist : rad_ * 2.6f;
        const float cp = std::cos(vw.pitch), sp = std::sin(vw.pitch), cyw = std::cos(vw.yaw), syw = std::sin(vw.yaw);
        const float tx = c_[0] + vw.panx, ty = c_[1] + vw.pany, tz = c_[2] + vw.panz;
        const float ex = tx + dist * cp * cyw, ey = ty + dist * cp * syw, ez = tz + dist * sp;
        float fx = tx - ex, fy = ty - ey, fz = tz - ez;
        const float fl = std::sqrt(fx * fx + fy * fy + fz * fz);
        fx /= fl;
        fy /= fl;
        fz /= fl;
        float rx = fy, ry = -fx;
        const float rl = (std::max)(1e-6f, std::sqrt(rx * rx + ry * ry));
        rx /= rl;
        ry /= rl;
        const float rz = 0.f;
        const float ux = ry * fz - rz * fy, uy = rz * fx - rx * fz, uz = rx * fy - ry * fx;
        const float focal_y = static_cast<float>(H) * 0.5f / std::tan(0.5f * (vw.studio > 0.5f ? 0.42f : 0.75f)); // ~43 deg vertical
        // the view's aspect is the window's: x spans W pixels over aspect * the vertical extent
        const float focal_x = focal_y * (static_cast<float>(W) / static_cast<float>(H)) / vw.aspect;
        const float near_z = (std::max)(0.01f, dist * 0.01f);
        const float mid_x = static_cast<float>(W) * 0.5f, mid_y = static_cast<float>(H) * 0.5f;
        // the lighter copy only where what it moves stays under a pixel
        const float to_model = std::sqrt((ex - c_[0]) * (ex - c_[0]) + (ey - c_[1]) * (ey - c_[1]) + (ez - c_[2]) * (ez - c_[2])) - rad_;
        const bool light_copy = lighter && !ltris_.empty() && to_model > 0.f && lcell_ * focal_y < to_model;
        const auto& vs = light_copy ? lverts_ : verts_;
        const auto& ts = light_copy ? ltris_ : tris_;
        const int nv = static_cast<int>(vs.size()), nt = static_cast<int>(ts.size());
        sv_.resize(vs.size());
        px_.resize(static_cast<std::size_t>(W) * H);
        zb_.resize(static_cast<std::size_t>(W) * H);
        constexpr int kPart = 16384, kBand = 32;
        g_p3d_pool.run((nv + kPart - 1) / kPart, [&](int k) {
            for (int i = k * kPart, end = (std::min)(nv, i + kPart); i < end; ++i) {
                const V& p = vs[static_cast<std::size_t>(i)];
                const float dx = p.x - ex, dy = p.y - ey, dz = p.z - ez;
                const float z = dx * fx + dy * fy + dz * fz;
                SV& s = sv_[static_cast<std::size_t>(i)];
                if (!(z >= near_z)) {
                    s.iz = 0.f;
                    continue;
                }
                s.iz = 1.f / z;
                s.sx = mid_x + (dx * rx + dy * ry + dz * rz) * s.iz * focal_x;
                s.sy = mid_y - (dx * ux + dy * uy + dz * uz) * s.iz * focal_y;
            }
        });
        // the triangles that show, sorted into bands of rows, each slice of them on its own: their order is kept
        const int nb = (H + kBand - 1) / kBand, ns = (std::min)(16, (nt + 4095) / 4096);
        const auto bin = [&](int s, int b, bool blended) -> std::vector<std::uint32_t>& {
            return bins_[static_cast<std::size_t>((s * nb + b) * 2 + (blended ? 1 : 0))];
        };
        if (bins_.size() < static_cast<std::size_t>(ns * nb * 2)) bins_.resize(static_cast<std::size_t>(ns * nb * 2));
        g_p3d_pool.run(ns, [&](int s) {
            for (int b = 0; b < nb; ++b) {
                bin(s, b, false).clear();
                bin(s, b, true).clear();
            }
            const int end = static_cast<int>(static_cast<std::int64_t>(nt) * (s + 1) / ns);
            for (int i = static_cast<int>(static_cast<std::int64_t>(nt) * s / ns); i < end; ++i) {
                const T& t = ts[static_cast<std::size_t>(i)];
                const SV &A = sv_[t.a], &B = sv_[t.b], &C = sv_[t.c];
                if (!(A.iz > 0.f && B.iz > 0.f && C.iz > 0.f)) continue;
                const float area = (B.sx - A.sx) * (C.sy - A.sy) - (C.sx - A.sx) * (B.sy - A.sy);
                if (!(std::fabs(area) > 1e-6f)) continue;
                if (cull_ && t.amode == 0 && area > 0.f) continue; // the back of a solid face, as in the scene
                int x0, x1, y0, y1;
                if (!box(A, B, C, W, H, x0, x1, y0, y1)) continue;
                for (int b = y0 / kBand; b <= y1 / kBand; ++b) bin(s, b, t.amode == 2).push_back(static_cast<std::uint32_t>(i));
            }
        });
        float light[3] = {-fx * 0.55f + 0.3f, -fy * 0.55f + 0.25f, -fz * 0.55f + 0.8f};
        const float ll = std::sqrt(light[0] * light[0] + light[1] * light[1] + light[2] * light[2]);
        for (float& l : light) l /= ll;
        // the box the model stands on, for its shadow
        float bx0 = 1e9f, bx1 = -1e9f, by_0 = 1e9f, by_1 = -1e9f, bz0 = 1e9f;
        const bool studio = vw.studio > 0.5f;
        if (studio)
            for (const V& p : vs) bx0 = (std::min)(bx0, p.x), bx1 = (std::max)(bx1, p.x), by_0 = (std::min)(by_0, p.y), by_1 = (std::max)(by_1, p.y), bz0 = (std::min)(bz0, p.z);
        g_p3d_pool.run(nb, [&](int b) {
            const int by0 = b * kBand, by1 = (std::min)(H, by0 + kBand) - 1;
            for (int y = by0; studio && y <= by1; ++y) {
                const float up = (mid_y - (static_cast<float>(y) + 0.5f)) / focal_y;
                std::uint32_t* row = px_.data() + static_cast<std::size_t>(y) * W;
                for (int x = 0; x < W; ++x) {
                    const float side = (static_cast<float>(x) + 0.5f - mid_x) / focal_x;
                    const float dx = fx + rx * side + ux * up, dy = fy + ry * side + uy * up, dz = fz + rz * side + uz * up;
                    float k = 0.93f - 0.10f * static_cast<float>(y) / static_cast<float>(H); // (the wall behind)
                    if (dz < -1e-4f) {
                        const float t = (bz0 - ez) / dz, gx = ex + dx * t, gy = ey + dy * t;
                        const float ox = (std::max)((std::max)(bx0 + 0.15f - gx, gx - bx1 + 0.15f), 0.f), oy = (std::max)((std::max)(by_0 + 0.15f - gy, gy - by_1 + 0.15f), 0.f);
                        const float far_off = std::exp(-(std::max)(0.f, t - dist) / (dist * 1.5f));
                        k += (0.80f - k) * far_off;
                        k *= 1.f - 0.62f * std::exp(-std::sqrt(ox * ox + oy * oy) / (0.10f * rad_ + 0.12f));
                    }
                    const auto c = [&](float v) { return static_cast<std::uint32_t>((std::clamp)(v * k, 0.f, 1.f) * 255.f); };
                    row[x] = 0xFF000000u | (c(1.04f) << 16) | (c(1.0f) << 8) | c(0.97f);
                }
            }
            for (int y = by0; !studio && y <= by1; ++y) {
                const float t = static_cast<float>(y) / static_cast<float>(H);
                const std::uint32_t r = static_cast<std::uint32_t>(70 - 48 * t), g = static_cast<std::uint32_t>(80 - 56 * t),
                                    bl = static_cast<std::uint32_t>(98 - 70 * t);
                std::fill_n(px_.data() + static_cast<std::size_t>(y) * W, W, 0xFF000000u | (bl << 16) | (g << 8) | r);
            }
            std::fill_n(zb_.data() + static_cast<std::size_t>(by0) * W, static_cast<std::size_t>(by1 - by0 + 1) * W, 0.f);
            // the solid / cut-out triangles, then the blended ones over them (no depth write)
            for (const bool blended : {false, true})
                for (int s = 0; s < ns; ++s)
                    for (const std::uint32_t i : bin(s, b, blended)) fill(ts[i], vs, light, px_.data(), W, H, by0, by1);
        });
        if (vw.paths <= 0.5f) return;
        // paths: 2 px lines, full colour where visible, dimmed where the model hides them
        auto proj = [&](const float* p, float& sx, float& sy, float& z) {
            const float dx = p[0] - ex, dy = p[1] - ey, dz = p[2] - ez;
            z = dx * fx + dy * fy + dz * fz;
            if (!(z >= near_z)) return false;
            sx = mid_x + (dx * rx + dy * ry + dz * rz) / z * focal_x;
            sy = mid_y - (dx * ux + dy * uy + dz * uz) / z * focal_y;
            return true;
        };
        const int wide = (std::max)(2, static_cast<int>(2.f * scale + 0.5f));
        for (const auto& sg : psegs_) {
            float ax, ay, az, bx, by, bz;
            if (!proj(sg.a, ax, ay, az) || !proj(sg.b, bx, by, bz)) continue;
            const int steps = (std::min)(4000, (std::max)(1, static_cast<int>((std::max)(std::fabs(bx - ax), std::fabs(by - ay)))));
            // (each pixel of a line once a segment: the dimmed ones would add up)
            const bool flat = std::fabs(bx - ax) >= std::fabs(by - ay);
            for (int i = 0; i <= steps; ++i) {
                const float t = static_cast<float>(i) / static_cast<float>(steps);
                const float x = ax + (bx - ax) * t, y = ay + (by - ay) * t, z = az + (bz - az) * t;
                for (int o = 0; o < wide; ++o) {
                    const int xi = static_cast<int>(x) + (flat ? 0 : o), yi = static_cast<int>(y) + (flat ? o : 0);
                    if (xi < 0 || yi < 0 || xi >= W || yi >= H) continue;
                    const std::size_t pi = static_cast<std::size_t>(yi) * W + xi;
                    if ((z - 0.05f - z * 0.01f) * zb_[pi] <= 1.f) {
                        px_[pi] = sg.col;
                    } else {
                        const std::uint32_t was = px_[pi], c = sg.col;
                        auto mixc = [&](int s) { return ((((was >> s) & 0xFFu) * 2u + ((c >> s) & 0xFFu)) / 3u) << s; };
                        px_[pi] = 0xFF000000u | mixc(0) | mixc(8) | mixc(16);
                    }
                }
            }
        }
    }
    // Draws the view as it stands now and hands the picture over. While it turns its size follows what this computer
    // manages in time (the two lowest steps: from the lighter copy); at rest it is the full model at twice the canvas.
    void picture(bool rest) {
        static constexpr float kScale[] = {0.75f, 1.f, 1.f, 1.25f, 1.5f, 2.f};
        P3DView vw;
        {
            std::lock_guard<std::mutex> lk(mu_);
            vw = req_view_;
        }
        const bool loading = built_key_ != build_key_;
        const float scale = (std::min)(rest ? 2.f : (loading ? 1.f : kScale[size_]),
                                       (std::min)(static_cast<float>(kMaxW) / static_cast<float>(vw.w),
                                                  static_cast<float>(kMaxH) / static_cast<float>(vw.h)));
        const int W = (std::clamp)(static_cast<int>(static_cast<float>(vw.w) * scale + 0.5f), 16, kMaxW);
        const int H = (std::clamp)(static_cast<int>(static_cast<float>(vw.h) * scale + 0.5f), 16, kMaxH);
        last_ = clock::now();
        render(vw, W, H, scale, !rest && !loading && size_ < 2);
        const float ms = std::chrono::duration<float, std::milli>(clock::now() - last_).count();
        if (!rest && !loading) {
            // what the next step up would take; it is only taken when that is well within the time
            float up = size_ < 5 ? kScale[size_ + 1] / kScale[size_] : 1.f;
            up *= up;
            if (size_ == 1 && !ltris_.empty()) up = static_cast<float>(tris_.size()) / static_cast<float>(ltris_.size());
            slow_ = ms > 10.f ? slow_ + 1 : 0;
            calm_ = ms * up < 6.5f ? calm_ + 1 : 0;
            if (slow_ >= 3 && size_ > 0) --size_, slow_ = calm_ = 0;
            else if (calm_ >= 20 && size_ < 5) ++size_, slow_ = calm_ = 0;
        }
        drawn_ = vw;
        full_ = rest;
        std::lock_guard<std::mutex> lk(mu_);
        res_px_.swap(px_);
        res_w_ = W;
        res_h_ = H;
        fresh_ = true;
        info_.shown_key = build_key_;
        info_.ntris = static_cast<int>(tris_.size());
        info_.radius = rad_;
        info_.missing = missing_;
        info_.simple = simple_;
    }
    void run() {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
        using std::chrono::milliseconds;
        for (;;) {
            bool rest = false, build_it = false, sleep = false;
            {
                std::unique_lock<std::mutex> lk(mu_);
                for (;;) {
                    if (quit_) return;
                    if (asleep_) {
                        cv_.wait(lk);
                        continue;
                    }
                    if (req_key_ != built_key_) {
                        build_it = true;
                        break;
                    }
                    const bool turned = std::memcmp(&req_view_, &drawn_, sizeof(P3DView)) != 0;
                    if (!turned && full_) {
                        // nobody has had it on the screen for a while: the model goes, and is loaded again if asked for
                        if (cv_.wait_for(lk, std::chrono::seconds(10)) == std::cv_status::timeout &&
                            clock::now() - asked_ > std::chrono::seconds(30) && !tris_.empty()) {
                            asleep_ = sleep = true;
                            built_key_ = ~0ull;
                            info_.done_key = 0;
                            info_.stage = P3DStage::waiting;
                            info_.frac = 0.f;
                            break;
                        }
                        continue;
                    }
                    // 60 a second at most while it turns; the full picture once it has stopped
                    const auto at = last_ + milliseconds(turned ? 13 : 150);
                    if (clock::now() >= at) {
                        rest = !turned;
                        break;
                    }
                    cv_.wait_until(lk, at);
                }
            }
            try {
                if (sleep) {
                    clear_model();
                } else if (build_it) {
                    // (openOMSI's locks are shared with the simulation: held by a thread that has to wait its turn, it would too)
                    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_NORMAL);
                    load();
                    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
                } else {
                    picture(rest);
                }
            } catch (...) { // (out of memory: a picture less, not the end of the program)
            }
        }
    }
    std::mutex mu_; // what the UI and the worker share: from here to asked_
    std::condition_variable cv_;
    std::thread th_;
    bool quit_ = false, fresh_ = false, asleep_ = false;
    std::vector<Preview3DItem> req_items_;
    std::filesystem::path req_root_;
    std::uint64_t req_key_ = 0;
    std::uint64_t build_key_ = ~0ull; // the items being loaded or loaded (the worker writes it, under the lock)
    P3DView req_view_;
    std::vector<std::uint32_t> res_px_;
    int res_w_ = 0, res_h_ = 0;
    P3DInfo info_;
    clock::time_point asked_{};
    // worker only
    std::uint64_t built_key_ = ~0ull; // the items whose model is whole
    bool had_picture_ = false, full_ = false, cull_ = false, simple_ = false;
    P3DView drawn_;
    clock::time_point last_{};
    int size_ = 3, slow_ = 0, calm_ = 0, missing_ = 0;
    std::vector<V> verts_, lverts_; // l...: the lighter copy
    std::vector<T> tris_, ltris_;
    std::vector<std::uint32_t> starts_; // where each mesh of a bus begins in verts_
    float lcell_ = 1.f;
    std::vector<PSeg> psegs_;
    std::vector<Tex> texs_;
    std::unordered_map<std::string, int> tex_index_, name_index_;
    std::vector<SV> sv_;
    std::vector<std::vector<std::uint32_t>> bins_;
    std::vector<std::uint32_t> px_;
    std::vector<float> zb_;
    float c_[3] = {0.f, 0.f, 0.f};
    float rad_ = 1.f;
};

// A viewer's picture on the card. ImGui's own textures wait for the card to finish everything it has each time one of
// them changes (a frame lost for every step of a turning bus); this one is filled by the frame's own command list, out
// of a ring of upload buffers. Kept as long as the program runs: there is one for each viewer.
struct P3DCard {
    static constexpr int kRing = 5; // (one more than the frames that can be in flight, and one spare)
    ImGuiContext* ctx = nullptr;
    gfx::dx12::ComPtr<ID3D12Resource> tex, up[kRing];
    std::uint8_t* at[kRing]{};
    std::size_t room[kRing]{};
    int slot = 0;
    std::uint64_t gpu = 0;
    std::vector<std::uint32_t> px; // the newest picture, until a frame takes it along
    int w = 0, h = 0;
    bool fresh = false;
};
gfx::dx12::ComPtr<ID3D12Resource> p3d_resource(ID3D12Device* dev, D3D12_HEAP_TYPE heap, const D3D12_RESOURCE_DESC& d,
                                               D3D12_RESOURCE_STATES st) {
    D3D12_HEAP_PROPERTIES hp{};
    hp.Type = heap;
    hp.CreationNodeMask = hp.VisibleNodeMask = 1;
    gfx::dx12::ComPtr<ID3D12Resource> r;
    if (FAILED(dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &d, st, nullptr, IID_PPV_ARGS(r.GetAddressOf())))) r.Reset();
    return r;
}
P3DCard* p3d_card() {
    auto* c = new P3DCard{};
    c->ctx = ImGui::GetCurrentContext();
    std::uint64_t cpu = 0;
    ID3D12Device* dev = g_p3d_slot_fn(cpu, c->gpu);
    if (dev) {
        D3D12_RESOURCE_DESC d{};
        d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        d.Width = Preview3DRenderer::kMaxW;
        d.Height = Preview3DRenderer::kMaxH;
        d.DepthOrArraySize = 1;
        d.MipLevels = 1;
        d.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        d.SampleDesc.Count = 1;
        c->tex = p3d_resource(dev, D3D12_HEAP_TYPE_DEFAULT, d, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    }
    if (c->tex) dev->CreateShaderResourceView(c->tex.Get(), nullptr, D3D12_CPU_DESCRIPTOR_HANDLE{static_cast<SIZE_T>(cpu)});
    else omsi::log::warn("3D preview: no texture for its picture");
    return c;
}
// (an ImGui draw callback, right before the picture is drawn)
void p3d_copy(const ImDrawList*, const ImDrawCmd* cmd) {
    auto* c = static_cast<P3DCard*>(cmd->UserCallbackData);
    const auto* rs = static_cast<const ImGui_ImplDX12_RenderState*>(ImGui::GetPlatformIO().Renderer_RenderState);
    if (!c || !c->fresh || !rs || !rs->CommandList) return;
    c->fresh = false;
    const std::size_t line = static_cast<std::size_t>(c->w) * 4, pitch = (line + 255) & ~static_cast<std::size_t>(255);
    const std::size_t need = pitch * static_cast<std::size_t>(c->h);
    c->slot = (c->slot + 1) % P3DCard::kRing;
    auto& up = c->up[c->slot];
    if (c->room[c->slot] < need) {
        D3D12_RESOURCE_DESC d{};
        d.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        d.Width = need;
        d.Height = d.DepthOrArraySize = d.MipLevels = 1;
        d.SampleDesc.Count = 1;
        d.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        c->room[c->slot] = 0;
        c->at[c->slot] = nullptr;
        up = p3d_resource(rs->Device, D3D12_HEAP_TYPE_UPLOAD, d, D3D12_RESOURCE_STATE_GENERIC_READ);
        const D3D12_RANGE none{0, 0};
        void* p = nullptr;
        if (!up || FAILED(up->Map(0, &none, &p))) return;
        c->at[c->slot] = static_cast<std::uint8_t*>(p);
        c->room[c->slot] = need;
    }
    for (int y = 0; y < c->h; ++y)
        std::memcpy(c->at[c->slot] + pitch * static_cast<std::size_t>(y), c->px.data() + static_cast<std::size_t>(y) * c->w, line);
    D3D12_RESOURCE_BARRIER b{};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition.pResource = c->tex.Get();
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    b.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_DEST;
    rs->CommandList->ResourceBarrier(1, &b);
    D3D12_TEXTURE_COPY_LOCATION to{}, from{};
    to.pResource = c->tex.Get();
    to.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    from.pResource = up.Get();
    from.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    from.PlacedFootprint.Footprint.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    from.PlacedFootprint.Footprint.Width = static_cast<UINT>(c->w);
    from.PlacedFootprint.Footprint.Height = static_cast<UINT>(c->h);
    from.PlacedFootprint.Footprint.Depth = 1;
    from.PlacedFootprint.Footprint.RowPitch = static_cast<UINT>(pitch);
    rs->CommandList->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
    std::swap(b.Transition.StateBefore, b.Transition.StateAfter);
    rs->CommandList->ResourceBarrier(1, &b);
}

// one viewer = one renderer + one texture + its camera
struct Preview3DPane {
    Preview3DRenderer r;
    ImTextureData tex; // OpenGL
    bool tex_registered = false;
    P3DCard* card = nullptr; // Direct3D 12
    std::vector<std::uint32_t> px;
    int pw = 0, ph = 0; // the size of its newest picture (0: none yet)
    P3DInfo info;
    P3DView view;
    std::vector<Preview3DItem> items;
    std::uint64_t items_key = 0;
    std::string title;
    bool open = false;
    ImVec2 pos{};
    int ntris = 0;
    float radius = 1.f;
    bool show_paths = false; // "View path" button on the canvas
    const char* wait = nullptr; // what is being read before there are items to show (null: nothing)
    float bar = 0.f, bar_t = 0.f; // the loading bar: how far it is drawn, seconds since it began
};
Preview3DPane g_p3d_win;  // "View in 3D" floating window
Preview3DPane g_p3d_side; // the catalog selection
Preview3DPane g_p3d_browser; // the file picked in the CatalogBrowser (right column)

std::uint64_t preview3d_key(const std::vector<Preview3DItem>& items) {
    std::uint64_t h = 1469598103934665603ull;
    for (const auto& it : items) {
        const auto s = it.path.wstring();
        for (const wchar_t c : s) h = (h ^ static_cast<std::uint64_t>(c)) * 1099511628211ull;
        const float f[6] = {it.dx, it.dy, it.dz, it.yaw, it.length, it.radius};
        for (const float v : f) {
            std::uint32_t b;
            std::memcpy(&b, &v, 4);
            h = (h ^ b) * 1099511628211ull;
        }
        h ^= it.spline ? 0x9e37ull : 0x51ull;
        if (it.bus) {
            h = (h ^ 0xb05ull) * 1099511628211ull;
            for (const wchar_t c : it.paint.wstring()) h = (h ^ static_cast<std::uint64_t>(c)) * 1099511628211ull;
            for (const char c : it.paint_label) h = (h ^ static_cast<std::uint8_t>(c)) * 1099511628211ull;
        }
    }
    return h;
}

void preview3d_set(Preview3DPane& P, const std::string& title, std::vector<Preview3DItem> items) {
    const auto key = preview3d_key(items);
    if (key != P.items_key) {
        P.view = P3DView{};
        P.items_key = key;
        P.items = std::move(items);
        P.bar = 0.f;
    }
    P.title = title;
    P.open = true;
    P.wait = nullptr;
}

void preview3d_open(const std::string& title, std::vector<Preview3DItem> items) {
    preview3d_set(g_p3d_win, title, std::move(items));
    g_p3d_win.pos = ImGui::GetMousePos();
}

bool preview3d_button(const char* id) {
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(3.f, 0.f));
    const bool hit = ImGui::SmallButton(id);
    ImGui::PopStyleVar();
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", i18n::tr_lit("Ver en 3D (girar, zoom, mover)"));
    return hit;
}

// The pane's newest picture, drawn over p0 .. p1 (a plain background while there is none).
void preview3d_image(Preview3DPane& P, bool fresh, ImDrawList* dl, ImVec2 p0, ImVec2 p1) {
    const char* backend = ImGui::GetIO().BackendRendererName;
    ImTextureRef id;
    if (g_p3d_slot_fn && backend && std::strcmp(backend, "imgui_impl_dx12") == 0) {
        if (!P.card || P.card->ctx != ImGui::GetCurrentContext()) P.card = p3d_card();
        if (P.card->tex) {
            if (fresh) {
                P.card->px.swap(P.px);
                P.card->w = P.pw;
                P.card->h = P.ph;
                P.card->fresh = true;
            }
            if (P.card->fresh) dl->AddCallback(p3d_copy, P.card);
            if (P.card->w > 0) id = ImTextureRef(static_cast<ImTextureID>(P.card->gpu));
        }
    } else {
        if (!P.tex_registered) {
            P.tex.Create(ImTextureFormat_RGBA32, Preview3DRenderer::kMaxW, Preview3DRenderer::kMaxH);
            std::memset(P.tex.GetPixels(), 0, static_cast<std::size_t>(P.tex.GetSizeInBytes()));
            ImGui::RegisterUserTexture(&P.tex);
            P.tex_registered = true;
        }
        if (fresh) {
            for (int y = 0; y < P.ph; ++y)
                std::memcpy(P.tex.GetPixelsAt(0, y), P.px.data() + static_cast<std::size_t>(y) * P.pw, static_cast<std::size_t>(P.pw) * 4);
            P.tex.UpdateRect = ImTextureRect{0, 0, static_cast<unsigned short>(P.pw), static_cast<unsigned short>(P.ph)};
            P.tex.Updates.resize(0);
            P.tex.Updates.push_back(P.tex.UpdateRect);
            if (P.tex.Status == ImTextureStatus_OK) P.tex.SetStatus(ImTextureStatus_WantUpdates);
        }
        if (P.pw > 0) id = P.tex.GetTexRef();
    }
    if (!id._TexData && id._TexID == ImTextureID_Invalid) {
        const ImU32 top = IM_COL32(70, 80, 98, 255), low = IM_COL32(22, 24, 28, 255);
        dl->AddRectFilledMultiColor(p0, p1, top, top, low, low);
        return;
    }
    // (stretched, its last pixels would mix with what an older, larger picture left beside them)
    const float in = static_cast<float>(P.pw) < p1.x - p0.x ? 0.5f : 0.f;
    constexpr float tw = static_cast<float>(Preview3DRenderer::kMaxW), th = static_cast<float>(Preview3DRenderer::kMaxH);
    dl->AddImage(id, p0, p1, ImVec2(in / tw, in / th),
                 ImVec2((static_cast<float>(P.pw) - in) / tw, (static_cast<float>(P.ph) - in) / th));
}

// the interactive canvas of a pane (inside the current window)
void preview3d_canvas(Preview3DPane& P, const std::filesystem::path& omsi_root, ImVec2 sz) {
    sz.x = (std::max)(64.f, sz.x);
    sz.y = (std::max)(48.f, sz.y);
    if (!P.items.empty()) P.r.request(P.items, omsi_root, P.items_key);
    const bool fresh = P.r.fetch(P.px, P.pw, P.ph, P.info);
    P.ntris = P.info.ntris;
    P.radius = P.info.radius;
    const ImVec2 p0 = ImGui::GetCursorScreenPos(), p1(p0.x + sz.x, p0.y + sz.y);
    ImGui::SetNextItemAllowOverlap();
    ImGui::InvisibleButton("##p3d_canvas", sz, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
    const bool hov = ImGui::IsItemHovered();
    const ImGuiIO& io = ImGui::GetIO();
    P3DView v = P.view;
    if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0.f)) {
        v.yaw -= io.MouseDelta.x * 0.01f;
        v.pitch = (std::clamp)(v.pitch + io.MouseDelta.y * 0.01f, -1.5f, 1.5f);
    }
    const float dist = v.dist > 0.f ? v.dist : P.radius * 2.6f;
    if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Right, 0.f)) {
        const float k = dist * 0.0018f;
        const float cyw = std::cos(v.yaw), syw = std::sin(v.yaw), sp = std::sin(v.pitch), cp = std::cos(v.pitch);
        // screen right / up in world
        const float rx = -syw, ry = cyw;
        const float ux = -sp * cyw, uy = -sp * syw, uz = cp;
        v.panx += (-rx * io.MouseDelta.x + ux * io.MouseDelta.y) * k;
        v.pany += (-ry * io.MouseDelta.x + uy * io.MouseDelta.y) * k;
        v.panz += (uz * io.MouseDelta.y) * k;
    }
    if (hov && io.MouseWheel != 0.f) v.dist = (std::clamp)(dist * std::pow(0.88f, io.MouseWheel), P.radius * 0.15f, P.radius * 60.f);
    if (hov && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) v = P3DView{};
    v.aspect = sz.x / sz.y;
    v.paths = P.show_paths ? 1.f : 0.f;
    v.w = static_cast<int>(sz.x + 0.5f);
    v.h = static_cast<int>(sz.y + 0.5f);
    P.view = v;
    if (!P.items.empty()) P.r.view(v);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    preview3d_image(P, fresh, dl, p0, p1);
    const bool loading = P.wait || (!P.items.empty() && P.info.done_key != P.items_key);
    P.bar_t = loading ? P.bar_t + io.DeltaTime : 0.f;
    if (!loading) P.bar = 0.f;
    if (P.bar_t > 0.15f) { // (what is there at once has no bar flashing by)
        // the last model stays behind it, dimmed, until the new one has its shape
        if (P.pw > 0 && (P.wait || P.info.shown_key != P.items_key)) dl->AddRectFilled(p0, p1, IM_COL32(16, 18, 24, 170));
        char text[160];
        if (P.wait) std::snprintf(text, sizeof(text), "%s", P.wait);
        else if (P.info.stage == P3DStage::meshes)
            std::snprintf(text, sizeof(text), i18n::tr_lit("Mallas %d de %d"), P.info.n, P.info.m);
        else if (P.info.stage == P3DStage::textures)
            std::snprintf(text, sizeof(text), i18n::tr_lit("Texturas %d de %d"), P.info.n, P.info.m);
        else
            std::snprintf(text, sizeof(text), "%s", !P.items.empty() && P.items.front().bus ? i18n::tr_lit("Preparando el bus...")
                                                                                           : i18n::tr_lit("Cargando..."));
        const float frac = P.wait ? 0.f : P.info.frac;
        P.bar = (std::max)(P.bar, P.bar + (frac - P.bar) * (std::min)(1.f, io.DeltaTime * 8.f));
        char pct[16];
        std::snprintf(pct, sizeof(pct), "%d%%", static_cast<int>(P.bar * 100.f + 0.5f));
        const float lh = ImGui::GetTextLineHeight(), x0 = p0.x + 12.f, x1 = p1.x - 12.f, by = p1.y - 14.f;
        dl->AddRectFilled(ImVec2(p0.x, by - lh - 12.f), p1, ImGui::GetColorU32(theme::rgb(theme::crust, 0.82f)));
        dl->AddText(ImVec2(x0, by - lh - 5.f), ImGui::GetColorU32(theme::rgb(theme::text)), text);
        dl->AddText(ImVec2(x1 - ImGui::CalcTextSize(pct).x, by - lh - 5.f), ImGui::GetColorU32(theme::rgb(theme::text)), pct);
        dl->AddRectFilled(ImVec2(x0, by), ImVec2(x1, by + 5.f), IM_COL32(255, 255, 255, 36), 2.5f);
        if (P.bar > 0.005f)
            dl->AddRectFilled(ImVec2(x0, by), ImVec2(x0 + (x1 - x0) * P.bar, by + 5.f), ImGui::GetColorU32(theme::rgb(theme::accent)), 2.5f);
        // a light that runs along it: it is at work also where a step takes its time
        const float t = std::fmod(static_cast<float>(ImGui::GetTime()) * 0.7f, 1.f), lw = (x1 - x0) * 0.18f;
        const float s0 = x0 - lw + (x1 - x0 + lw) * t;
        dl->AddRectFilled(ImVec2((std::max)(x0, s0), by), ImVec2((std::min)(x1, s0 + lw), by + 5.f), IM_COL32(255, 255, 255, 60), 2.5f);
    }
    {
        // "View path": draws the paths of the .sco / .sli over the model
        const char* lab = omsi::ui::i18n::tr_lit("View path");
        const ImVec2 ts = ImGui::CalcTextSize(lab);
        const ImVec2 bsz(ts.x + 20.f, ts.y + 8.f);
        ImGui::SetCursorScreenPos(ImVec2(p0.x + sz.x - bsz.x - 8.f, p0.y + 8.f));
        const bool on = P.show_paths;
        ImGui::PushStyleColor(ImGuiCol_Button, on ? theme::rgb(theme::accent) : theme::rgb(theme::crust, 0.78f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, on ? theme::rgb(theme::accent_hi) : theme::rgb(theme::surface_hi));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, theme::rgb(theme::accent_lo));
        ImGui::PushStyleColor(ImGuiCol_Text, on ? theme::rgb(theme::crust) : theme::rgb(theme::text));
        if (ImGui::Button(lab, bsz)) P.show_paths = !P.show_paths;
        ImGui::PopStyleColor(4);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip(omsi::ui::i18n::tr_lit("Muestra los paths del .sco / .sli: ambar autos, verde peatones, azul rieles.\n"
                              "El chevron marca el sentido."));
        ImGui::SetCursorScreenPos(p0); // (an item of the canvas's size last: a window may end right after it)
        ImGui::Dummy(sz);
    }
    if (loading || P.items.empty()) return;
    const bool bus = P.items.front().bus;
    float ty = p0.y + 10.f;
    const auto say = [&](const char* t) {
        dl->AddText(ImVec2(p0.x + 10.f, ty), IM_COL32(230, 210, 120, 255), t);
        ty += ImGui::GetTextLineHeightWithSpacing();
    };
    if (P.ntris == 0) say(bus ? i18n::tr_lit("No se pudo cargar este bus") : i18n::tr_lit("Sin malla para mostrar"));
    else if (P.info.simple) say(i18n::tr_lit("Vista simple: openOMSI no pudo abrir este bus"));
    if (bus && P.info.missing > 0) {
        char text[120];
        std::snprintf(text, sizeof(text), i18n::tr_lit("Faltan %d archivos de malla"), P.info.missing);
        say(text);
    }
}
