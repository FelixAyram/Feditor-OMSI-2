GeoJobResult download_tile_aerial_satellite(const SatelliteProvider provider, const TileWgs84Bounds& bounds,
                                            const float tile_size_m, const int output_px,
                                            const std::filesystem::path& out_jpg, const std::string& key,
                                            const std::string& custom_url_template) {
    GeoJobResult r{};
    std::string api_key = key;
    const HRESULT co_hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    struct CoScope {
        bool active = false;
        ~CoScope() {
            if (active) CoUninitialize();
        }
    } co_scope;
    co_scope.active = SUCCEEDED(co_hr);

    if (output_px < 64) {
        r.message = omsi::ui::i18n::tr_lit("Resolucion invalida");
        return r;
    }
    if (!wgs84_bounds_sane(bounds)) {
        r.message = omsi::ui::i18n::tr_lit("Bounds WGS84 invalidos — revisa ref lat/lon");
        return r;
    }
    const auto* source = aerial_source(provider);
    if (source && api_key.empty() && (source->key == AerialKey::MapTiler || source->key == AerialKey::Google)) {
        r.message = aerial_key_missing(provider);
        return r;
    }
    if (provider == SatelliteProvider::GeoportalPlOrto || provider == SatelliteProvider::GeoportalPlOrtoHiRes) {
        if (!bounds_in_poland(bounds)) {
            r.message = omsi::ui::i18n::tr_lit("Geoportal ORTO: solo Polonia (lat 49-55, lon 14-24.5)");
            return r;
        }
    }
    if (provider == SatelliteProvider::GcbaAerial2017 && !bounds_in_caba(bounds)) {
        r.message = omsi::ui::i18n::tr_lit("GCBA 2017: solo Ciudad de Buenos Aires (lat -34.5 a -34.8, lon -58.3 a -58.7)");
        return r;
    }
    if (provider == SatelliteProvider::IgnArgentinaVant && !bounds_in_argentina(bounds)) {
        r.message = omsi::ui::i18n::tr_lit("IGN VANT: solo Argentina (lat -55 a -21, lon -74 a -53)");
        return r;
    }
    if (provider == SatelliteProvider::CustomAerialUrl && custom_url_template.empty()) {
        r.message = omsi::ui::i18n::tr_lit("Custom URL: elige preset o escribe plantilla {z}/{x}/{y}");
        return r;
    }
    if (provider == SatelliteProvider::GoogleMapTiles) {
        int status = 0;
        const auto session = google_tiles_session(api_key, status);
        if (session.empty()) {
            r.message = aerial_refusal(provider, status == 200 ? 403 : status);
            return r;
        }
        api_key = session + "&key=" + api_key;
    }
    if (provider == SatelliteProvider::GoogleStaticMaps) {
        r.message = omsi::ui::i18n::tr_lit("Usa download_tile_aerial_google_static");
        return r;
    }
    if (provider == SatelliteProvider::OmsiLinkAerial || provider == SatelliteProvider::GcmodsBing ||
        provider == SatelliteProvider::GcmodsGoogle) {
        r.message = omsi::ui::i18n::tr_lit("Usa download_tile_aerial_omsi para OMSI/GCMods link");
        return r;
    }

    const double lat_mid = (bounds.south + bounds.north) * 0.5;
    // Always size zoom from the WGS84 footprint (611.5·cos(lat) for world tiles), not a stale 300 m.
    float size_m = tile_metric_size_from_bounds(bounds);
    if (size_m < 1.f) size_m = tile_size_m > 1.f ? tile_size_m : kWorldEquatorTileMeters;
    // Google mt*: scale=2/4 serves 512/1024 px per XYZ tile (real detail, not upscale). MapTiler: always 512.
    const int google_mt_scale =
        (provider == SatelliteProvider::GoogleMtSatellite) ? ((output_px >= 4096) ? 4 : 2) : provider == SatelliteProvider::MapTiler ? 2 : 1;
    const int closer = google_mt_scale == 4 ? 2 : google_mt_scale == 2 ? 1 : 0; // (levels a tile that dense stands for)
    const int tile_px = 256 * google_mt_scale;
    const int z_max = (source ? source->max_zoom : 22) - closer; // (closer than this there is nothing)
    int z = (std::min)(z_max, (std::max)(0, pick_zoom_for_tile(size_m, lat_mid, output_px) - closer));
    // Guarantee crop has enough *image* pixels before resize (account for hi-DPI tiles).
    for (; z < z_max; ++z) {
        const double span_px = std::abs(mercator_pixel_x(bounds.east, z) - mercator_pixel_x(bounds.west, z));
        if (span_px * static_cast<double>(google_mt_scale) >= static_cast<double>(output_px) * 0.98) break;
    }
    int x0 = 0, x1 = 0, y0 = 0, y1 = 0;
    constexpr std::int64_t kMaxAerialTiles = 1600; // 8K @ ~514 m → ~33×33 @ z21
    for (;;) {
        const TileXY t0 = latlon_to_tile(bounds.south, bounds.west, z);
        const TileXY t1 = latlon_to_tile(bounds.north, bounds.east, z);
        x0 = (std::min)(t0.x, t1.x);
        x1 = (std::max)(t0.x, t1.x);
        y0 = (std::min)(t0.y, t1.y);
        y1 = (std::max)(t0.y, t1.y);
        const int nx = x1 - x0 + 1;
        const int ny = y1 - y0 + 1;
        const std::int64_t bytes = static_cast<std::int64_t>(nx) * ny * tile_px * tile_px * 3;
        if (nx > 0 && ny > 0 && static_cast<std::int64_t>(nx) * ny <= kMaxAerialTiles &&
            bytes <= 512LL * 1024 * 1024)
            break;
        if (z <= 1) break;
        --z;
    }
    if (!aerial_tile_grid_ok(x0, x1, y0, y1, r, tile_px)) return r;

    const int tw = (x1 - x0 + 1) * tile_px;
    const int th = (y1 - y0 + 1) * tile_px;
    std::vector<std::uint8_t> mosaic(static_cast<std::size_t>(tw) * static_cast<std::size_t>(th) * 3, 30);

    struct TileJob {
        int tx = 0;
        int ty = 0;
        std::vector<std::uint8_t> rgb;
        UINT w = 0;
        UINT h = 0;
        bool ok = false;
    };
    std::vector<TileJob> jobs;
    jobs.reserve(static_cast<std::size_t>((x1 - x0 + 1) * (y1 - y0 + 1)));
    for (int ty = y0; ty <= y1; ++ty)
        for (int tx = x0; tx <= x1; ++tx) jobs.push_back(TileJob{tx, ty, {}, 0, 0, false});

    // Parallel HTTP + decode (WinHTTP sessions are per-call; ~16–32 workers cut 8K from minutes to seconds).
    const unsigned hw = std::thread::hardware_concurrency();
    const unsigned n_workers =
        (std::min)(32u, (std::max)(8u, hw == 0 ? 16u : hw * 2u));
    std::atomic<std::size_t> next_job{0};
    std::atomic<int> got{0};
    std::vector<std::thread> pool;
    pool.reserve(n_workers);
    // Where there is no photo that close, the level above, enlarged, takes its place. Esri answers a flat grey square
    // there ("Map data not yet available"), Bing nothing at all, Google an error; the city of Buenos Aires, one colour.
    struct Upper {
        std::vector<std::uint8_t> rgb;
        UINT w = 0, h = 0;
    };
    std::mutex upper_mu;
    std::map<std::tuple<int, int, int>, std::shared_ptr<const Upper>> uppers;
    std::atomic<int> coarse{0};
    std::atomic<int> last_bad{200}, silent{0};
    std::atomic<int> refused{0}; // the answer to a bad key, or to too many downloads: no use in asking for the rest
    std::atomic<bool> dead{false}; // (nor of a server that never answers)
    const auto blank = [provider](const std::vector<std::uint8_t>& p) {
        if (provider == SatelliteProvider::GcbaAerial2017) {
            for (std::size_t i = 3; i + 2 < p.size(); i += 3)
                if (p[i] != p[0] || p[i + 1] != p[1] || p[i + 2] != p[2]) return false;
            return true;
        }
        if (provider != SatelliteProvider::EsriWorldImagery) return false;
        std::size_t grey = 0, n = 0;
        for (std::size_t i = 0; i + 2 < p.size(); i += 3 * 7, ++n)
            grey += std::abs(p[i] - 204) < 6 && std::abs(p[i + 1] - 204) < 6 && std::abs(p[i + 2] - 204) < 6;
        return n > 0 && grey * 10 > n * 7;
    };
    for (unsigned wi = 0; wi < n_workers; ++wi) {
        pool.emplace_back([&, provider, z, api_key, custom_url_template, google_mt_scale]() {
            const HRESULT whr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            const bool co_own = SUCCEEDED(whr);
            // (a server that drops one answer of a hundred gets a second chance)
            const auto ask = [&](const std::wstring& u) {
                auto a = http::http_get(u);
                if (a.status == 0 || a.status >= 500) a = http::http_get(u);
                if (a.status == 401 || a.status == 403 || a.status == 429) refused = a.status;
                if (a.status != 200) last_bad = a.status;
                if (a.status == 0 && ++silent > 24 && got == 0) dead = true;
                return a;
            };
            while (!refused && !dead) {
                const std::size_t i = next_job.fetch_add(1, std::memory_order_relaxed);
                if (i >= jobs.size()) break;
                auto& job = jobs[i];
                const std::wstring url = satellite_tile_url(provider, z, job.tx, job.ty, api_key,
                                                           custom_url_template, google_mt_scale);
                if (url.empty()) continue;
                const auto resp = ask(url);
                if (refused) break;
                const bool here = resp.status == 200 && !resp.body.empty() && decode_image_rgb(resp.body, job.rgb, job.w, job.h);
                if (!here || blank(job.rgb)) {
                    for (int up = 1; up <= (std::min)(5, z) && !refused && !dead; ++up) {
                        const std::tuple<int, int, int> k{z - up, job.tx >> up, job.ty >> up};
                        std::shared_ptr<const Upper> pic;
                        {
                            std::lock_guard<std::mutex> lk(upper_mu);
                            if (const auto it = uppers.find(k); it != uppers.end()) pic = it->second;
                        }
                        if (!pic) {
                            auto got_up = std::make_shared<Upper>();
                            const auto ru = ask(satellite_tile_url(provider, z - up, job.tx >> up, job.ty >> up, api_key,
                                                                   custom_url_template, google_mt_scale));
                            if (ru.status != 200 || ru.body.empty() || !decode_image_rgb(ru.body, got_up->rgb, got_up->w, got_up->h) || blank(got_up->rgb))
                                got_up->w = 0;
                            pic = got_up;
                            std::lock_guard<std::mutex> lk(upper_mu);
                            uppers[k] = pic;
                        }
                        if (pic->w == 0 || pic->h == 0) continue;
                        const int side = 1 << up;
                        const float sw = static_cast<float>(pic->w) / static_cast<float>(side), sh = static_cast<float>(pic->h) / static_cast<float>(side);
                        const float ox = static_cast<float>(job.tx & (side - 1)) * sw, oy = static_cast<float>(job.ty & (side - 1)) * sh;
                        job.w = job.h = static_cast<UINT>(tile_px);
                        job.rgb.resize(static_cast<std::size_t>(tile_px) * tile_px * 3);
                        const auto px = [&](int x, int y, int c) {
                            x = (std::clamp)(x, 0, static_cast<int>(pic->w) - 1), y = (std::clamp)(y, 0, static_cast<int>(pic->h) - 1);
                            return static_cast<float>(pic->rgb[(static_cast<std::size_t>(y) * pic->w + static_cast<std::size_t>(x)) * 3 + static_cast<std::size_t>(c)]);
                        };
                        for (int y = 0; y < tile_px; ++y)
                            for (int x = 0; x < tile_px; ++x) {
                                const float fx = ox + (static_cast<float>(x) + 0.5f) * sw / static_cast<float>(tile_px) - 0.5f;
                                const float fy = oy + (static_cast<float>(y) + 0.5f) * sh / static_cast<float>(tile_px) - 0.5f;
                                const int ix = static_cast<int>(std::floor(fx)), iy = static_cast<int>(std::floor(fy));
                                const float u = fx - static_cast<float>(ix), v = fy - static_cast<float>(iy);
                                for (int c = 0; c < 3; ++c)
                                    job.rgb[(static_cast<std::size_t>(y) * tile_px + static_cast<std::size_t>(x)) * 3 + static_cast<std::size_t>(c)] = static_cast<std::uint8_t>(
                                        (px(ix, iy, c) * (1 - u) + px(ix + 1, iy, c) * u) * (1 - v) + (px(ix, iy + 1, c) * (1 - u) + px(ix + 1, iy + 1, c) * u) * v + 0.5f);
                            }
                        job.ok = true;
                        coarse.fetch_add(1, std::memory_order_relaxed);
                        got.fetch_add(1, std::memory_order_relaxed);
                        break;
                    }
                    continue;
                }
                if (static_cast<int>(job.w) != tile_px || static_cast<int>(job.h) != tile_px) { // (denser or coarser than expected)
                    std::vector<std::uint8_t> fit;
                    resize_bilinear_bgr(job.rgb, static_cast<int>(job.w), static_cast<int>(job.h), fit, tile_px, tile_px);
                    job.rgb = std::move(fit);
                    job.w = job.h = static_cast<UINT>(tile_px);
                }
                job.ok = true;
                got.fetch_add(1, std::memory_order_relaxed);
            }
            if (co_own) CoUninitialize();
        });
    }
    for (auto& t : pool) t.join();

    for (const auto& job : jobs) {
        if (!job.ok) continue;
        blit_bgr(mosaic, tw, th, (job.tx - x0) * tile_px, (job.ty - y0) * tile_px, job.rgb,
                 static_cast<int>(job.w), static_cast<int>(job.h));
    }

    // (OpenStreetMap turns a program away with the same drawing for every tile, and says all is well)
    if (provider == SatelliteProvider::OpenStreetMap && jobs.size() > 3 &&
        std::all_of(jobs.begin(), jobs.end(), [&](const TileJob& j) { return j.ok && j.rgb == jobs[0].rgb; }))
        refused = 403;
    const auto holes = std::count_if(jobs.begin(), jobs.end(), [](const TileJob& j) { return !j.ok; });
    const bool cut = holes * 20 > static_cast<std::ptrdiff_t>(jobs.size()) && (last_bad == 0 || last_bad >= 500); // (it would be kept with holes)
    if (got == 0 || refused || cut) {
        r.message = aerial_refusal(provider, refused ? refused.load() : last_bad == 200 ? 404 : last_bad.load());
        return r;
    }

    std::vector<std::uint8_t> cropped;
    int crop_w = tw;
    int crop_h = th;
    if (!crop_mosaic_to_bounds(mosaic, tw, th, x0, y0, z, bounds, cropped, crop_w, crop_h, tile_px)) {
        cropped = mosaic;
        crop_w = tw;
        crop_h = th;
    }

    std::vector<std::uint8_t> out_rgb;
    resize_bilinear_bgr(cropped, crop_w, crop_h, out_rgb, output_px, output_px);
    std::filesystem::create_directories(out_jpg.parent_path());
    if (!write_jpeg_rgb(out_jpg, output_px, output_px, out_rgb)) {
        r.message = omsi::ui::i18n::tr_lit("Error escribiendo JPEG");
        return r;
    }

    r.ok = true;
    r.output_path = out_jpg;
    {
        std::ostringstream msg;
        msg << satellite_provider_label(provider) << " z=" << z;
        if (google_mt_scale > 1) msg << " scale=" << google_mt_scale << "(" << tile_px << "px)";
        msg << ' ' << output_px << "px tiles=" << got.load() << "/" << jobs.size()
            << " enlarged=" << coarse.load() << " workers=" << n_workers << " size=" << std::fixed << std::setprecision(1) << size_m << "m"
            << " crop=" << crop_w << "x" << crop_h;
        r.message = msg.str();
    }
    if (provider == SatelliteProvider::GeoportalPlOrto) {
        write_aerial_sidecar(out_jpg, "Geoportal PL ORTO WMTS StandardResolution",
                             "orthophoto=latest aggregate (see geoportal.gov.pl skorowidze for flight dates)\r\n");
    } else if (provider == SatelliteProvider::GeoportalPlOrtoHiRes) {
        write_aerial_sidecar(out_jpg, "Geoportal PL ORTO WMTS HighResolution",
                             "orthophoto=hi-res aggregate (see geoportal.gov.pl skorowidze for flight dates)\r\n");
    } else if (provider == SatelliteProvider::GcbaAerial2017) {
        write_aerial_sidecar(out_jpg, "GCBA fotografias_aereas_2017_caba TMS",
                             "orthophoto=2017 CABA (GCBA USIG mapcache)\r\n");
    } else if (provider == SatelliteProvider::IgnArgentinaVant) {
        write_aerial_sidecar(out_jpg, "IGN Argentina mosaicos_vuelos_vant TMS",
                             "orthophoto=UAV mosaic (IGN Geoserver GWC)\r\n");
    } else if (provider == SatelliteProvider::GoogleMtSatellite) {
        std::ostringstream side;
        side << "experimental=1;scale=" << google_mt_scale << ";tile_px=" << tile_px
             << ";tos=violates Google Maps Platform ToS; local test only\r\n";
        write_aerial_sidecar(out_jpg, "Google mt*.google.com vt/lyrs=s&scale (unofficial)", side.str());
    }
    return r;
}

GeoJobResult download_tile_dtm_opentopodata(const TileWgs84Bounds& bounds, const int dim,
                                            std::vector<float>& out_heights) {
    GeoJobResult r{};
    if (dim < 2) {
        r.message = omsi::ui::i18n::tr_lit("dim invalida");
        return r;
    }

    struct Sample {
        double lat = 0.;
        double lon = 0.;
    };
    std::vector<Sample> samples;
    samples.reserve(static_cast<std::size_t>(dim * dim));
    for (int y = 0; y < dim; ++y) {
        const double fy = static_cast<double>(y) / static_cast<double>(dim - 1);
        const double lat = bounds.south + (bounds.north - bounds.south) * fy;
        for (int x = 0; x < dim; ++x) {
            const double fx = static_cast<double>(x) / static_cast<double>(dim - 1);
            const double lon = bounds.west + (bounds.east - bounds.west) * fx;
            samples.push_back({lat, lon});
        }
    }

    out_heights.assign(samples.size(), 0.f);
    const char* datasets[] = {"aster30m", "srtm30m"};
    const char* used_dataset = datasets[0];
    bool fetched = false;

    for (const char* dataset : datasets) {
        std::size_t idx = 0;
        bool batch_ok = true;
        while (idx < samples.size()) {
            const std::size_t end = (std::min)(idx + static_cast<std::size_t>(100), samples.size());
            std::ostringstream q;
            q << "https://api.opentopodata.org/v1/" << dataset << "?locations=";
            q << std::fixed;
            for (std::size_t i = idx; i < end; ++i) {
                if (i > idx) q << '|';
                q << samples[i].lat << ',' << samples[i].lon;
            }
            const std::wstring url(q.str().begin(), q.str().end());
            const auto resp = http::http_get(url);
            if (resp.status != 200) {
                batch_ok = false;
                break;
            }
            const auto vals = json_elevation_values(body_to_string(resp.body));
            if (vals.size() != end - idx) {
                batch_ok = false;
                break;
            }
            for (std::size_t j = 0; j < vals.size(); ++j)
                out_heights[idx + j] = static_cast<float>(vals[j]);
            idx = end;
            if (idx < samples.size()) std::this_thread::sleep_for(std::chrono::milliseconds(1100));
        }
        if (!batch_ok) continue;

        int valid = 0;
        for (float h : out_heights)
            if (!std::isnan(h)) ++valid;
        if (valid >= static_cast<int>(samples.size()) * 9 / 10) {
            used_dataset = dataset;
            fetched = true;
            break;
        }
    }

    if (!fetched) {
        r.message = omsi::ui::i18n::tr_lit("OpenTopoData sin datos (aster30m/srtm30m) — revisa bounds");
        return r;
    }

    fill_nan_heights(out_heights, dim);

    float base = out_heights.front();
    for (float h : out_heights)
        if (!std::isnan(h)) {
            base = h;
            break;
        }
    for (auto& h : out_heights) h -= base;

    r.ok = true;
    r.message = std::string("OpenTopoData ") + used_dataset + " OK puntos=" + std::to_string(out_heights.size()) +
                " base=" + std::to_string(base) + "m";
    return r;
}

std::optional<TileWgs84Bounds> tile_wgs84_bounds(const GlobalMap& global, const MapTileLayout& layout,
                                                 const std::int32_t grid_x, const std::int32_t grid_y,
                                                 const double ref_lat, const double ref_lon) {
    TileWgs84Bounds b{};
    const auto kind = detect_map_coord_kind(global);
    if (kind == MapCoordKind::WorldCoordinates) {
        latlon_from_world_grid(grid_x, grid_y, b);
        return b;
    }
    if (kind == MapCoordKind::GlobalTileNames) {
        const auto* metric = layout.find_grid(grid_x, grid_y);
        if (!metric) return std::nullopt;
        const auto stem = omsi::path_utf8(metric->tile_path.stem());
        f4f23ma::f32 lat = 0.f;
        if (!parse_latitude_from_global_tile_name(stem, lat)) return std::nullopt;
        const double size_m = metric->size_meters;
        const double m_lat = meters_per_degree_lat();
        const double m_lon = meters_per_degree_lon(static_cast<double>(lat));
        b.south = static_cast<double>(lat);
        b.north = b.south + size_m / m_lat;
        const double west_m = static_cast<double>(grid_x) * size_m;
        b.west = ref_lon + west_m / m_lon;
        b.east = b.west + size_m / m_lon;
        return b;
    }
    float size_m = kStandardTileMeters;
    if (const auto* metric = layout.find_grid(grid_x, grid_y)) size_m = metric->size_meters;
    latlon_from_classic_grid(grid_x, grid_y, ref_lat, ref_lon, static_cast<double>(size_m), b);
    return b;
}

// (the reader drops empty lines: an empty value moved all the ones after it one place up - a key ended as the reference
// longitude. Empty is written "-" now; what is left of that, numbers in the place of a key, is no key)
static std::string stored_key(const std::string& v) {
    const auto k = clean_aerial_key(v);
    return k.size() >= 8 && std::any_of(k.begin(), k.end(), [](char c) { return std::isalpha(static_cast<unsigned char>(c)) != 0; }) ? k : std::string{};
}
static std::string or_dash(const std::string& v) { return v.empty() ? "-" : v; }

static EditorGeoSettings load_editor_geo_settings_raw(const std::filesystem::path& map_root, bool* found) {
    EditorGeoSettings s{};
    const auto path = map_root / ".omsi_f4_editor.cfg";
    const auto doc = cfg::load_cfg_file(path);
    if (found) *found = doc.has_value();
    if (!doc) return s;
    if (doc->contains("[geo]") && !cfg::cfg_section(*doc, "[geo]").empty()) {
        const auto& v = cfg::cfg_section(*doc, "[geo]")[0];
        if (!v.empty()) {
            try {
                s.satellite_provider = aerial_or_default(static_cast<SatelliteProvider>(std::stoi(v[0])));
                // Esri was the usual one before the mark was written: whoever picks it now, with the mark, keeps it
                if (s.satellite_provider == SatelliteProvider::EsriWorldImagery && !(v.size() > 9 && v[9] == "fuentes2"))
                    s.satellite_provider = SatelliteProvider::GoogleMtSatellite;
            } catch (...) {
            }
        }
        if (v.size() > 1) {
            try {
                s.elevation_provider = static_cast<ElevationProvider>(std::stoi(v[1]));
            } catch (...) {
            }
        }
        if (v.size() > 2) s.maptiler_api_key = stored_key(v[2]);
        if (v.size() > 3) {
            try {
                s.ref_lat = std::stod(v[3]);
            } catch (...) {
            }
        }
        if (v.size() > 4) {
            try {
                s.ref_lon = std::stod(v[4]);
            } catch (...) {
            }
        }
        if (v.size() > 5) s.google_api_key = stored_key(v[5]);
        if (v.size() > 6) s.bing_api_key = stored_key(v[6]);
        if (v.size() > 7) s.custom_aerial_url = v[7].find("://") != std::string::npos ? v[7] : std::string{};
        if (v.size() > 8) {
            try {
                s.custom_aerial_preset = std::stoi(v[8]);
            } catch (...) {
            }
        }
    }
    if (doc->contains("[google]") && !cfg::cfg_section(*doc, "[google]").empty()) {
        const auto& v = cfg::cfg_section(*doc, "[google]")[0];
        if (!v.empty()) s.google_api_key = stored_key(v[0]);
        if (v.size() > 1) {
            try {
                s.ref_lat = std::stod(v[1]);
            } catch (...) {
            }
        }
        if (v.size() > 2) {
            try {
                s.ref_lon = std::stod(v[2]);
            } catch (...) {
            }
        }
    }
    if (doc->contains("[Editor_LinkAerial]") && !cfg::cfg_section(*doc, "[Editor_LinkAerial]").empty()) {
        const auto& v = cfg::cfg_section(*doc, "[Editor_LinkAerial]")[0];
        if (!v.empty()) s.editor_link_aerial = v[0];
    }
    if (s.editor_link_aerial.empty()) s.editor_link_aerial = gcmods_bing_satellite_link();
    if (doc->contains("[aerial]") && !cfg::cfg_section(*doc, "[aerial]").empty()) {
        const auto& v = cfg::cfg_section(*doc, "[aerial]")[0];
        if (!v.empty()) {
            s.tile_aerial_visible = (v[0] == "1" || v[0] == "true" || v[0] == "yes");
        }
        if (v.size() > 1) {
            try {
                s.aerial_resolution_pos = std::stoi(v[1]);
                if (s.aerial_resolution_pos < 0) s.aerial_resolution_pos = 0;
                if (s.aerial_resolution_pos > 5) s.aerial_resolution_pos = 5;
            } catch (...) {
            }
        }
    }
    if (doc->contains("[feditor_offsets]") && !cfg::cfg_section(*doc, "[feditor_offsets]").empty()) {
        const auto& v = cfg::cfg_section(*doc, "[feditor_offsets]")[0];
        float* dst[7] = {&s.g3_off_e, &s.g3_off_n, &s.g3_off_z, &s.g3_rot_deg, &s.sv_off_e, &s.sv_off_n, &s.sv_rot_deg};
        for (std::size_t i = 0; i < 7 && i < v.size(); ++i) {
            try {
                *dst[i] = std::stof(v[i]);
            } catch (...) {
            }
        }
    }
    return s;
}

// Geo/aerial provider + API keys are the user's, not the map's: a global copy next to the exe fills whatever the
// map's own .omsi_f4_editor.cfg does not define, so keys and providers do not have to be re-entered for every map.
// ref_lat/ref_lon, aerial visibility and resolution stay per map (they describe that map).
static std::filesystem::path editor_geo_global_root() {
    return options::editor_ui_prefs_path().parent_path();
}

EditorGeoSettings load_editor_geo_settings(const std::filesystem::path& map_root) {
    bool map_found = false;
    EditorGeoSettings s = load_editor_geo_settings_raw(map_root, &map_found);
    const auto groot = editor_geo_global_root();
    if (groot.empty() || groot == map_root) return s;
    bool g_found = false;
    const EditorGeoSettings g = load_editor_geo_settings_raw(groot, &g_found);
    if (!g_found) return s;
    if (!map_found) {
        s.satellite_provider = g.satellite_provider;
        s.elevation_provider = g.elevation_provider;
        s.custom_aerial_preset = g.custom_aerial_preset;
    }
    if (s.maptiler_api_key.empty()) s.maptiler_api_key = g.maptiler_api_key;
    if (s.bing_api_key.empty()) s.bing_api_key = g.bing_api_key;
    if (s.google_api_key.empty()) s.google_api_key = g.google_api_key;
    if (s.custom_aerial_url.empty()) s.custom_aerial_url = g.custom_aerial_url;
    return s;
}

std::string aerial_key_saved(const SatelliteProvider p) {
    const auto* src = aerial_source(p);
    if (!src || src->key == AerialKey::None) return {};
    const auto root = editor_geo_global_root();
    return root.empty() ? std::string{} : clean_aerial_key(aerial_key_of(load_editor_geo_settings_raw(root, nullptr), p));
}

namespace {

bool editor_cfg_ends_with_ci(const std::string& s, const std::string& suf) {
    if (s.size() < suf.size()) return false;
    for (std::size_t i = 0; i < suf.size(); ++i) {
        const auto a = static_cast<char>(std::tolower(static_cast<unsigned char>(s[s.size() - suf.size() + i])));
        const auto b = static_cast<char>(std::tolower(static_cast<unsigned char>(suf[i])));
        if (a != b) return false;
    }
    return true;
}

// Live map folder (strips *_actual / *_original). Prefs must survive workspace wipe of *_actual.
std::filesystem::path editor_cfg_live_map_root(const std::filesystem::path& map_root) {
    if (map_root.empty()) return map_root;
    const std::string name = omsi::path_utf8(map_root.filename());
    if (editor_cfg_ends_with_ci(name, "_actual") && name.size() > 7)
        return live_map_dir_from_folder(map_root); // (<OMSI>\.feditor\<Name>_actual -> maps\<Name>)
    if (editor_cfg_ends_with_ci(name, "_original") && name.size() > 9)
        return map_root.parent_path() / omsi::text_path(name.substr(0, name.size() - 9));
    return map_root;
}

std::vector<std::filesystem::path> editor_cfg_write_roots(const std::filesystem::path& map_root) {
    std::vector<std::filesystem::path> roots;
    if (!map_root.empty()) roots.push_back(map_root);
    const auto live = editor_cfg_live_map_root(map_root);
    if (!live.empty() && live != map_root) roots.push_back(live);
    return roots;
}

std::filesystem::path editor_cfg_resolve_path(const std::filesystem::path& map_root) {
    const auto primary = map_root / ".omsi_f4_editor.cfg";
    if (std::filesystem::exists(primary)) return primary;
    const auto live = editor_cfg_live_map_root(map_root) / ".omsi_f4_editor.cfg";
    if (std::filesystem::exists(live)) return live;
    return primary;
}

bool parse_cfg_bool(const std::string& x, bool fallback) {
    if (x == "1" || x == "true" || x == "yes") return true;
    if (x == "0" || x == "false" || x == "no") return false;
    return fallback;
}

void apply_vista_kv(EditorUiSettings& s, const std::string& key, const std::string& val) {
    if (key == "show_spline_ends") s.show_spline_ends = parse_cfg_bool(val, s.show_spline_ends);
    else if (key == "show_path_ends") s.show_path_ends = parse_cfg_bool(val, s.show_path_ends);
    else if (key == "show_path_rails") s.show_path_rails = parse_cfg_bool(val, s.show_path_rails);
    else if (key == "autofill_spline_ends") s.autofill_spline_ends = parse_cfg_bool(val, s.autofill_spline_ends);
    else if (key == "texmax256") {
        s.tex_max_256 = parse_cfg_bool(val, s.tex_max_256);
        s.tex_max_256_from_file = true;
    } else if (key == "min_screen_pct") {
        try {
            s.min_screen_size_pct = std::stof(val);
            // (0.6 was the default of 0.65 / 0.66, saved by every run: back to the new default 0)
            if (std::fabs(s.min_screen_size_pct - 0.6f) < 1e-4f) s.min_screen_size_pct = 0.f;
        } catch (...) {
        }
    } else if (key == "visual_radius_m") {
        try {
            s.editor_visual_radius_m = std::stof(val);
        } catch (...) {
        }
    } else if (key == "sim_hour") {
        try {
            s.sim_hour = std::stof(val);
            s.sim_hour_from_file = true;
        } catch (...) {
        }
    } else if (key == "path_style") {
        try {
            s.path_style = std::stoi(val) == 1 ? 1 : 0;
        } catch (...) {
        }
    } else if (key == "hide_onlyeditor_splines") {
        // (not read back: the editor always opens with the [onlyeditor] helpers shown - spawning a bus hides them)
    }
    else if (key == "language") {
        try {
            s.language = (std::clamp)(std::stoi(val), 0, omsi::ui::i18n::kLangCount - 1);
        } catch (...) {
        }
    } else if (key == "show_sco_origin") s.show_sco_origin = parse_cfg_bool(val, s.show_sco_origin);
    else if (key == "arrows_3d") s.arrows_3d = parse_cfg_bool(val, s.arrows_3d);
    else if (key == "hide_nodes") s.hide_nodes = parse_cfg_bool(val, s.hide_nodes);
    else if (key == "xyz_gizmo") s.xyz_gizmo = parse_cfg_bool(val, s.xyz_gizmo);
    else if (key == "xyz_gizmo_local") s.xyz_gizmo_local = parse_cfg_bool(val, s.xyz_gizmo_local);
    else if (key == "end_in_mesh") s.spawn_end_on_mesh = parse_cfg_bool(val, s.spawn_end_on_mesh);
    else if (key == "end_align_grad") s.end_align_grad = parse_cfg_bool(val, s.end_align_grad);
    else if (key == "conform_enabled") s.conform_enabled = parse_cfg_bool(val, s.conform_enabled);
    else if (key == "conform_same_start") s.conform_same_start = parse_cfg_bool(val, s.conform_same_start);
    else if (key == "conform_to_end") s.conform_to_end = parse_cfg_bool(val, s.conform_to_end);
    else if (key == "conform_rotation") s.conform_rotation = parse_cfg_bool(val, s.conform_rotation);
    else if (key == "conform_radius") s.conform_radius = parse_cfg_bool(val, s.conform_radius);
    else if (key == "spline_set_mode") s.spline_set_mode = parse_cfg_bool(val, s.spline_set_mode);
    else if (key == "conform_clearance_cm") {
        try {
            s.conform_clearance_cm = (std::clamp)(std::stof(std::string(val)), 0.f, 50.f);
        } catch (...) {
        }
    }
    else if (key == "ui_animations") s.ui_animations = parse_cfg_bool(val, s.ui_animations);
    else if (key == "invert_zoom") s.invert_zoom = parse_cfg_bool(val, s.invert_zoom);
    else if (key == "camera_wasd") s.camera_wasd = parse_cfg_bool(val, s.camera_wasd);
    else if (key == "camera_turn") s.camera_turn = val == "1" ? 1 : val == "2" ? 2 : 0;
    else if (key == "ui_sounds") s.ui_sounds = parse_cfg_bool(val, s.ui_sounds);
    else if (key == "union_ball_pct") {
        try {
            s.union_ball_screen_pct = std::stof(val);
        } catch (...) {
        }
    } else if (key == "grad_circle_pct") {
        try {
            s.grad_circle_screen_pct = std::stof(val);
        } catch (...) {
        }
    } else if (key == "tile_radius") {
        try {
            s.editor_tile_radius = std::stoi(val);
        } catch (...) {
        }
    } else if (key == "place_feedback") s.place_feedback = parse_cfg_bool(val, s.place_feedback);
    else if (key == "place_feedback_volume") {
        try {
            s.place_feedback_volume = std::stof(val);
        } catch (...) {
        }
    } else if (key == "sfx_pack") {
        if (!val.empty()) s.sfx_pack = val;
    } else if (key == "hints_ignore") s.hints_ignore = parse_cfg_bool(val, s.hints_ignore);
    else if (key == "spline_stick_chain") s.spline_stick_chain = parse_cfg_bool(val, s.spline_stick_chain);
    else if (key == "spline_fill_chain") s.spline_fill_chain = parse_cfg_bool(val, s.spline_fill_chain);
    else if (key == "street_auto_cross") s.street_auto_cross = parse_cfg_bool(val, s.street_auto_cross);
    else if (key == "street_cross_follow") s.street_cross_follow = parse_cfg_bool(val, s.street_cross_follow);
    else if (key == "street_guides") s.street_guides = parse_cfg_bool(val, s.street_guides);
    else if (key == "terrain_brush_mode") {
        try {
            s.terrain_brush_mode = std::stoi(val);
        } catch (...) {
        }
    } else if (key == "terrain_brush_speed") {
        try {
            s.terrain_brush_speed = std::stof(val);
        } catch (...) {
        }
    } else if (key == "sim_month") {
        try {
            s.sim_month = std::stoi(val);
        } catch (...) {
        }
    } else if (key == "sim_day") {
        try {
            s.sim_day = std::stoi(val);
        } catch (...) {
        }
    } else if (key == "sim_year") {
        try {
            s.sim_year = std::stoi(val);
        } catch (...) {
        }
    } else if (key == "chrono_date") {
        try {
            s.chrono_date = std::stoi(val);
        } catch (...) {
        }
    } else if (key == "chrono_map") {
        s.chrono_map = val;
    } else if (key == "time_running") {
        s.time_running = val == "1";
    } else if (key == "time_speed") {
        try {
            s.time_speed = std::stof(val);
        } catch (...) {
        }
    } else if (key == "timezone_h") {
        try {
            s.timezone_h = std::stof(val);
        } catch (...) {
        }
    } else if (key == "weather_id") {
        try {
            s.weather_id = std::stoi(val);
        } catch (...) {
        }
    } else if (key == "show_sun_shadows") s.show_sun_shadows = parse_cfg_bool(val, s.show_sun_shadows);
    else if (key == "shaft_plus") s.shaft_plus = parse_cfg_bool(val, s.shaft_plus);
    else if (key == "wet_roads") s.wet_roads = parse_cfg_bool(val, s.wet_roads);
    else if (key == "fog_enabled") s.fog_enabled = parse_cfg_bool(val, s.fog_enabled);
    else if (key == "parked_cars_on") s.parked_cars_on = parse_cfg_bool(val, s.parked_cars_on);
    else if (key == "show_onlyeditor_objects") {
        // (not read back, see hide_onlyeditor_splines)
    }
    else if (key == "shadow_distance_m") {
        try {
            s.shadow_distance_m = std::stof(val);
        } catch (...) {
        }
    }
    else if (key == "vsync") s.vsync = parse_cfg_bool(val, s.vsync);
    else if (key == "reach_500") s.reach_500_set = parse_cfg_bool(val, s.reach_500_set); // (no gfx_ in its name: not below, where it was never read)
    else if (key == "laptop_defaults") s.laptop_defaults = parse_cfg_bool(val, s.laptop_defaults);
    else if (key == "world_sound_enabled") s.world_sound_enabled = parse_cfg_bool(val, s.world_sound_enabled);
    else if (key == "world_sound_volume") {
        try {
            s.world_sound_volume = std::stof(val);
        } catch (...) {
        }
    }
    else if (key.rfind("gfx_", 0) == 0) {
        float v = 0.f;
        try {
            v = std::stof(val);
        } catch (...) {
            return;
        }
        if (!std::isfinite(v)) return;
        auto in = [&](float lo, float hi) { return (std::clamp)(v, lo, hi); };
        const int i = static_cast<int>(in(0.f, 100.f));
        auto& g = s.gfx;
        // (gfx_msaa: written up to 1.29, where 8 was what the Ultra preset set: that preset has 4 now)
        if (key == "gfx_msaa") g.msaa = i >= 4 ? 4 : i >= 2 ? 2 : 1;
        else if (key == "gfx_samples") g.msaa = i >= 8 ? 8 : i >= 4 ? 4 : i >= 2 ? 2 : 1;
        else if (key == "gfx_post_aa") g.post_aa = (std::min)(i, 2);
        else if (key == "gfx_still_aa") g.still_aa = i != 0;
        else if (key == "gfx_scale") g.render_scale = in(0.25f, 2.f);
        else if (key == "gfx_upscale") g.upscale = (std::min)(i, 3);
        else if (key == "gfx_upscale_sharpen") g.upscale_sharpen = in(0.f, 1.f);
        else if (key == "gfx_dynamic_scale") g.dynamic_scale = i != 0;
        else if (key == "gfx_dynamic_scale_min") g.dynamic_scale_min = in(0.5f, 1.f);
        else if (key == "gfx_fps_limit") g.fps_limit = v < 0.f ? -1 : v < 1.f ? 0 : static_cast<int>(in(20.f, 500.f));
        else if (key == "gfx_vrr") g.vrr = i != 0;
        else if (key == "gfx_keep_fps") g.keep_fps = i != 0;
        else if (key == "gfx_keep_fps_target") g.keep_fps_target = i <= 0 ? 0 : i <= 30 ? 30 : 60;
        else if (key == "gfx_aniso") {
            g.aniso = i >= 16 ? 16 : i >= 8 ? 8 : i >= 4 ? 4 : i >= 2 ? 2 : 1;
            // (settings kept by a version without these two: on where the PC draws the high qualities. Their own lines come later)
            g.live_reflections = i >= 16;
            g.tree_density = i >= 8 ? 1 : 0;
            g.street_water = i >= 8 ? 1 : 0;
            g.street_water_quality = i >= 16 ? 1 : 0;
            g.simple_shading = i <= 1; // (the lowest quality)
            g.fixed_reflections = i > 1;
        }
        else if (key == "gfx_ao") g.ao = in(0.f, 1.f);
        else if (key == "gfx_bloom") g.bloom = in(0.f, 1.f);
        else if (key == "gfx_relief") g.relief = in(0.f, 1.f);
        else if (key == "gfx_relief_def") s.relief_default_set = i != 0;
        else if (key == "gfx_simple_shading") g.simple_shading = i != 0;
        else if (key == "gfx_fixed_reflections") g.fixed_reflections = i != 0;
        else if (key == "gfx_pbr") g.material_maps = i != 0;
        else if (key == "gfx_window_rooms") g.window_rooms = i != 0;
        else if (key == "gfx_wall_shapes") g.wall_shapes = i != 0;
        else if (key == "gfx_surface_detect") g.surface_detect = i != 0;
        // (a second chain: the compiler takes no more than 128 of them in one)
        if (key == "gfx_sharpen") g.sharpen = in(0.f, 1.f);
        else if (key == "gfx_style") g.style = (std::min)(i, omsi::kPictureStyleCount - 1);
        else if (key == "gfx_brightness") g.brightness = in(-1.f, 1.f);
        else if (key == "gfx_edge_fog") g.edge_fog = i != 0;
        else if (key == "gfx_color_filter") g.color_filter = (std::min)(i, 4);
        else if (key == "gfx_color_filter_amount") g.color_filter_amount = in(0.f, 1.f);
        else if (key == "gfx_text_scale") g.text_scale = in(0.9f, 1.4f);
        else if (key == "gfx_mirrors") g.mirrors = i != 0;
        else if (key == "gfx_mirror_shadows") g.mirror_shadows = i != 0;
        else if (key == "gfx_mirror_distance") g.mirror_distance = in(30.f, 800.f);
        else if (key == "gfx_mirror_px") g.mirror_px = i >= 1024 ? 1024 : i >= 512 ? 512 : 256;
        else if (key == "gfx_mirror_hz") g.mirror_hz = (std::clamp)(i, 0, 60);
        else if (key == "gfx_mirror_min_px") g.mirror_min_px = (std::clamp)(i, 1, 20);
        else if (key == "gfx_reflections") g.live_reflections = i != 0;
        else if (key == "gfx_reflect_px") g.reflect_px = i >= 1024 ? 1024 : i >= 512 ? 512 : i >= 256 ? 256 : i >= 128 ? 128 : 64;
        else if (key == "gfx_reflect_every") g.reflect_every = (std::clamp)(i, 1, 16);
        else if (key == "gfx_reflect_amount") g.reflect_amount = in(0.f, 1.f);
        else if (key == "gfx_reflect_distance") g.reflect_distance = in(30.f, 400.f);
        else if (key == "tutorial_seen") g.tutorial_seen = i != 0;
        else if (key == "support_seen") g.support_seen = i != 0;
        else if (key == "support_minutes") g.support_minutes = i;
        else if (key == "tutorial_done") g.tutorial_done = i;
        else if (key == "bus_susp_limit") g.bus_susp_limit = i != 0;
        else if (key == "bus_susp_cm") g.bus_susp_cm = in(2.f, 25.f);
        else if (key == "bus_tyre_fine") g.bus_tyre_fine = i != 0;
        else if (key == "bus_precise") g.bus_precise = i != 0;
        else if (key == "bus_labels") g.bus_labels = i != 0;
        else if (key == "bus_damage") g.bus_damage = i != 0;
        else if (key == "gfx_bus_full_tex") g.bus_full_tex = i != 0;
        else if (key == "gfx_tree_density") g.tree_density = (std::clamp)(i, 0, 2);
        else if (key == "gfx_tree_shapes") g.tree_shapes = i != 0;
        else if (key == "gfx_street_water") g.street_water = (std::clamp)(i, 0, 2);
        else if (key == "gfx_street_water_quality") g.street_water_quality = (std::clamp)(i, 0, 2);
        else if (key == "gfx_street_water_drive") g.street_water_drive = i != 0;
        // (a chain of its own: the compiler takes no more than 128 one inside another)
        if (key == "minimap") g.minimap = i != 0;
        else if (key == "minimap_x") g.minimap_x = in(0.f, 1.f);
        else if (key == "minimap_y") g.minimap_y = in(0.f, 1.f);
        else if (key == "minimap_px") g.minimap_px = in(140.f, 1200.f);
        else if (key == "minimap_m") g.minimap_m = in(60.f, 450.f);
        else if (key == "discord_presence") g.discord = i != 0;
        else if (key == "gfx_perf_panel") g.perf_panel = (std::min)(i, 2);
        else if (key == "gfx_no_log") g.no_log = i != 0;
        else if (key == "gfx_tex_edge") g.tex_edge = v >= 512.f ? 512 : v >= 256.f ? 256 : 128;
    }
    else if (key == "shadow_map_size") {
        try {
            s.shadow_map_size = static_cast<std::uint32_t>(std::stoul(val));
        } catch (...) {
        }
    }
}

bool write_editor_geo_cfg(const std::filesystem::path& map_root, const EditorGeoSettings& geo) {
    if (map_root.empty()) return false;
    std::error_code ec;
    std::filesystem::create_directories(map_root, ec);
    const auto path = map_root / ".omsi_f4_editor.cfg";
    omsi::fsutil::break_link(path); // copy-on-write workspace: never write through a link
    std::ofstream out(path, std::ios::trunc | std::ios::binary); // (binary: "\r\n" was written as "\r\r\n")
    if (!out) return false;
    // (full precision: with the stream's default 6 digits ref lat 52.534581 was saved as 52.5346 - the map,
    //  its aerial and the Google 3D / Street View came back up to ~5 m off after every reload)
    out.precision(12);
    out << "[geo]\r\n";
    out << static_cast<int>(geo.satellite_provider) << "\r\n";
    out << static_cast<int>(geo.elevation_provider) << "\r\n";
    out << or_dash(geo.maptiler_api_key) << "\r\n";
    out << geo.ref_lat << "\r\n";
    out << geo.ref_lon << "\r\n";
    out << or_dash(geo.google_api_key) << "\r\n";
    out << or_dash(geo.bing_api_key) << "\r\n";
    out << or_dash(geo.custom_aerial_url) << "\r\n";
    out << geo.custom_aerial_preset << "\r\n";
    out << "fuentes2\r\n";
    out << "\r\n[google]\r\n";
    out << or_dash(geo.google_api_key) << "\r\n";
    out << geo.ref_lat << "\r\n";
    out << geo.ref_lon << "\r\n";
    out << "\r\n[Editor_LinkAerial]\r\n";
    out << geo.editor_link_aerial << "\r\n";
    out << "\r\n[aerial]\r\n";
    out << (geo.tile_aerial_visible ? "1" : "0") << "\r\n";
    out << geo.aerial_resolution_pos << "\r\n";
    out << "\r\n[feditor_offsets]\r\n";
    out << geo.g3_off_e << "\r\n" << geo.g3_off_n << "\r\n" << geo.g3_off_z << "\r\n" << geo.g3_rot_deg << "\r\n";
    out << geo.sv_off_e << "\r\n" << geo.sv_off_n << "\r\n" << geo.sv_rot_deg << "\r\n";
    return static_cast<bool>(out);
}

bool write_editor_ui_cfg(const std::filesystem::path& path, const EditorUiSettings& ui) {
    if (path.empty()) return false;
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    // Write to a temp file and swap it in: a crash/kill mid-write used to leave a truncated cfg, which then
    // loaded as "all defaults". Binary mode so the explicit \r\n is not expanded to \r\r\n.
    auto tmp = path;
    tmp += ".tmp";
    omsi::fsutil::break_link(tmp); // copy-on-write workspace: never write through a link
    std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    // [vista] = flechas/rails — global for every map; also mirrored in [ui] for compat.
    out << "[vista]\r\n";
    out << "show_spline_ends=" << (ui.show_spline_ends ? "1" : "0") << "\r\n";
    out << "show_path_ends=" << (ui.show_path_ends ? "1" : "0") << "\r\n";
    out << "show_path_rails=" << (ui.show_path_rails ? "1" : "0") << "\r\n";
    out << "autofill_spline_ends=" << (ui.autofill_spline_ends ? "1" : "0") << "\r\n";
    out << "texmax256=" << (ui.tex_max_256 ? "1" : "0") << "\r\n";
    out << "visual_radius_m=" << ui.editor_visual_radius_m << "\r\n";
    out << "min_screen_pct=" << ui.min_screen_size_pct << "\r\n";
    out << "sim_hour=" << ui.sim_hour << "\r\n";
    out << "sim_month=" << ui.sim_month << "\r\n";
    out << "sim_day=" << ui.sim_day << "\r\n";
    out << "sim_year=" << ui.sim_year << "\r\n";
    out << "time_running=" << (ui.time_running ? 1 : 0) << "\r\n";
    out << "time_speed=" << ui.time_speed << "\r\n";
    out << "chrono_date=" << ui.chrono_date << "\r\n";
    out << "chrono_map=" << ui.chrono_map << "\r\n";
    out << "timezone_h=" << ui.timezone_h << "\r\n";
    out << "weather_id=" << ui.weather_id << "\r\n";
    out << "show_sun_shadows=" << (ui.show_sun_shadows ? "1" : "0") << "\r\n";
    out << "shaft_plus=" << (ui.shaft_plus ? "1" : "0") << "\r\n";
    out << "wet_roads=" << (ui.wet_roads ? "1" : "0") << "\r\n";
    out << "fog_enabled=" << (ui.fog_enabled ? "1" : "0") << "\r\n";
    out << "parked_cars_on=" << (ui.parked_cars_on ? "1" : "0") << "\r\n";
    out << "show_onlyeditor_objects=" << (ui.show_onlyeditor_objects ? "1" : "0") << "\r\n";
    out << "shadow_distance_m=" << ui.shadow_distance_m << "\r\n";
    out << "vsync=" << (ui.vsync ? "1" : "0") << "\r\n";
    out << "world_sound_enabled=" << (ui.world_sound_enabled ? "1" : "0") << "\r\n";
    out << "world_sound_volume=" << ui.world_sound_volume << "\r\n";
    out << "shadow_map_size=" << ui.shadow_map_size << "\r\n";
    out << "gfx_samples=" << ui.gfx.msaa << "\r\n";
    out << "gfx_post_aa=" << ui.gfx.post_aa << "\r\n";
    out << "gfx_still_aa=" << (ui.gfx.still_aa ? 1 : 0) << "\r\n";
    out << "gfx_scale=" << ui.gfx.render_scale << "\r\n";
    out << "gfx_upscale=" << ui.gfx.upscale << "\r\n";
    out << "gfx_upscale_sharpen=" << ui.gfx.upscale_sharpen << "\r\n";
    out << "gfx_dynamic_scale=" << (ui.gfx.dynamic_scale ? 1 : 0) << "\r\n";
    out << "gfx_dynamic_scale_min=" << ui.gfx.dynamic_scale_min << "\r\n";
    out << "gfx_fps_limit=" << ui.gfx.fps_limit << "\r\n";
    out << "gfx_vrr=" << (ui.gfx.vrr ? 1 : 0) << "\r\n";
    out << "gfx_keep_fps=" << (ui.gfx.keep_fps ? 1 : 0) << "\r\n";
    out << "gfx_keep_fps_target=" << ui.gfx.keep_fps_target << "\r\n";
    out << "gfx_aniso=" << ui.gfx.aniso << "\r\n";
    out << "gfx_ao=" << ui.gfx.ao << "\r\n";
    out << "gfx_bloom=" << ui.gfx.bloom << "\r\n";
    out << "gfx_relief=" << ui.gfx.relief << "\r\n";
    out << "reach_500=" << (ui.reach_500_set ? 1 : 0) << "\r\n";
    out << "gfx_relief_def=" << (ui.relief_default_set ? 1 : 0) << "\r\n";
    out << "gfx_simple_shading=" << (ui.gfx.simple_shading ? 1 : 0) << "\r\n";
    out << "gfx_fixed_reflections=" << (ui.gfx.fixed_reflections ? 1 : 0) << "\r\n";
    out << "gfx_pbr=" << (ui.gfx.material_maps ? 1 : 0) << "\r\n";
    out << "gfx_window_rooms=" << (ui.gfx.window_rooms ? 1 : 0) << "\r\n";
    out << "gfx_wall_shapes=" << (ui.gfx.wall_shapes ? 1 : 0) << "\r\n";
    out << "gfx_surface_detect=" << (ui.gfx.surface_detect ? 1 : 0) << "\r\n";
    out << "gfx_sharpen=" << ui.gfx.sharpen << "\r\n";
    out << "gfx_style=" << ui.gfx.style << "\r\n";
    out << "gfx_color_filter=" << ui.gfx.color_filter << "\r\n";
    out << "gfx_color_filter_amount=" << ui.gfx.color_filter_amount << "\r\n";
    out << "gfx_text_scale=" << ui.gfx.text_scale << "\r\n";
    out << "gfx_mirrors=" << (ui.gfx.mirrors ? 1 : 0) << "\r\n";
    out << "gfx_mirror_shadows=" << (ui.gfx.mirror_shadows ? 1 : 0) << "\r\n";
    out << "gfx_mirror_distance=" << ui.gfx.mirror_distance << "\r\n";
    out << "gfx_mirror_px=" << ui.gfx.mirror_px << "\r\n";
    out << "gfx_mirror_hz=" << ui.gfx.mirror_hz << "\r\n";
    out << "gfx_mirror_min_px=" << ui.gfx.mirror_min_px << "\r\n";
    out << "gfx_reflections=" << (ui.gfx.live_reflections ? 1 : 0) << "\r\n";
    out << "gfx_reflect_px=" << ui.gfx.reflect_px << "\r\n";
    out << "gfx_reflect_every=" << ui.gfx.reflect_every << "\r\n";
    out << "gfx_reflect_amount=" << ui.gfx.reflect_amount << "\r\n";
    out << "gfx_reflect_distance=" << ui.gfx.reflect_distance << "\r\n";
    out << "tutorial_seen=" << (ui.gfx.tutorial_seen ? 1 : 0) << "\r\n";
    out << "support_seen=" << (ui.gfx.support_seen ? 1 : 0) << "\r\n";
    out << "support_minutes=" << ui.gfx.support_minutes << "\r\n";
    out << "tutorial_done=" << ui.gfx.tutorial_done << "\r\n";
    out << "bus_susp_limit=" << (ui.gfx.bus_susp_limit ? 1 : 0) << "\r\n";
    out << "bus_susp_cm=" << ui.gfx.bus_susp_cm << "\r\n";
    out << "bus_tyre_fine=" << (ui.gfx.bus_tyre_fine ? 1 : 0) << "\r\n";
    out << "bus_precise=" << (ui.gfx.bus_precise ? 1 : 0) << "\r\n";
    out << "bus_labels=" << (ui.gfx.bus_labels ? 1 : 0) << "\r\n";
    out << "bus_damage=" << (ui.gfx.bus_damage ? 1 : 0) << "\r\n";
    out << "gfx_bus_full_tex=" << (ui.gfx.bus_full_tex ? 1 : 0) << "\r\n";
    out << "gfx_tree_density=" << ui.gfx.tree_density << "\r\n";
    out << "gfx_tree_shapes=" << (ui.gfx.tree_shapes ? 1 : 0) << "\r\n";
    out << "gfx_street_water=" << ui.gfx.street_water << "\r\n";
    out << "gfx_street_water_quality=" << ui.gfx.street_water_quality << "\r\n";
    out << "gfx_street_water_drive=" << (ui.gfx.street_water_drive ? 1 : 0) << "\r\n";
    out << "minimap=" << (ui.gfx.minimap ? 1 : 0) << "\r\n";
    out << "minimap_x=" << ui.gfx.minimap_x << "\r\n";
    out << "minimap_y=" << ui.gfx.minimap_y << "\r\n";
    out << "minimap_px=" << ui.gfx.minimap_px << "\r\n";
    out << "minimap_m=" << ui.gfx.minimap_m << "\r\n";
    out << "discord_presence=" << (ui.gfx.discord ? 1 : 0) << "\r\n";
    out << "gfx_perf_panel=" << ui.gfx.perf_panel << "\r\n";
    out << "gfx_no_log=" << (ui.gfx.no_log ? 1 : 0) << "\r\n";
    out << "gfx_tex_edge=" << ui.gfx.tex_edge << "\r\n";
    out << "gfx_brightness=" << ui.gfx.brightness << "\r\n";
    out << "gfx_edge_fog=" << (ui.gfx.edge_fog ? 1 : 0) << "\r\n";
    out << "laptop_defaults=" << (ui.laptop_defaults ? "1" : "0") << "\r\n";
    out << "path_style=" << ui.path_style << "\r\n";
    out << "hide_onlyeditor_splines=" << (ui.hide_onlyeditor_splines ? "1" : "0") << "\r\n";
    out << "language=" << ui.language << "\r\n";
    out << "show_sco_origin=" << (ui.show_sco_origin ? "1" : "0") << "\r\n";
    out << "arrows_3d=" << (ui.arrows_3d ? "1" : "0") << "\r\n";
    out << "hide_nodes=" << (ui.hide_nodes ? "1" : "0") << "\r\n";
    out << "xyz_gizmo=" << (ui.xyz_gizmo ? "1" : "0") << "\r\n";
    out << "xyz_gizmo_local=" << (ui.xyz_gizmo_local ? "1" : "0") << "\r\n";
    out << "end_in_mesh=" << (ui.spawn_end_on_mesh ? "1" : "0") << "\r\n";
    out << "end_align_grad=" << (ui.end_align_grad ? "1" : "0") << "\r\n";
    out << "conform_enabled=" << (ui.conform_enabled ? "1" : "0") << "\r\n";
    out << "conform_same_start=" << (ui.conform_same_start ? "1" : "0") << "\r\n";
    out << "conform_to_end=" << (ui.conform_to_end ? "1" : "0") << "\r\n";
    out << "conform_radius=" << (ui.conform_radius ? "1" : "0") << "\r\n";
    out << "conform_rotation=" << (ui.conform_rotation ? "1" : "0") << "\r\n";
    out << "spline_set_mode=" << (ui.spline_set_mode ? "1" : "0") << "\r\n";
    out << "conform_clearance_cm=" << ui.conform_clearance_cm << "\r\n";
    out << "ui_animations=" << (ui.ui_animations ? "1" : "0") << "\r\n";
    out << "invert_zoom=" << (ui.invert_zoom ? "1" : "0") << "\r\n";
    out << "camera_wasd=" << (ui.camera_wasd ? "1" : "0") << "\r\n";
    out << "camera_turn=" << ui.camera_turn << "\r\n";
    out << "ui_sounds=" << (ui.ui_sounds ? "1" : "0") << "\r\n";
    out << "union_ball_pct=" << ui.union_ball_screen_pct << "\r\n";
    out << "grad_circle_pct=" << ui.grad_circle_screen_pct << "\r\n";
    out << "tile_radius=" << ui.editor_tile_radius << "\r\n";
    out << "place_feedback=" << (ui.place_feedback ? "1" : "0") << "\r\n";
    out << "place_feedback_volume=" << ui.place_feedback_volume << "\r\n";
    out << "sfx_pack=" << ui.sfx_pack << "\r\n";
    out << "hints_ignore=" << (ui.hints_ignore ? "1" : "0") << "\r\n";
    out << "spline_stick_chain=" << (ui.spline_stick_chain ? "1" : "0") << "\r\n";
    out << "spline_fill_chain=" << (ui.spline_fill_chain ? "1" : "0") << "\r\n";
    out << "street_auto_cross=" << (ui.street_auto_cross ? "1" : "0") << "\r\n";
    out << "street_cross_follow=" << (ui.street_cross_follow ? "1" : "0") << "\r\n";
    out << "street_guides=" << (ui.street_guides ? "1" : "0") << "\r\n";
    // Positional [ui] keeps mode/speed too, but the key=value copy is what wins on load (parsed after [ui]).
    out << "terrain_brush_mode=" << ui.terrain_brush_mode << "\r\n";
    out << "terrain_brush_speed=" << ui.terrain_brush_speed << "\r\n";
    out << "\r\n[spawn_random]\r\n";
    out << "enabled=" << (ui.spawn_random ? "1" : "0") << "\r\n";
    out << "mode=" << ui.spawn_random_mode << "\r\n";
    out << "fav_cat=" << ui.spawn_random_fav_cat << "\r\n";
    out << "folder=" << omsi::path_utf8(ui.spawn_random_folder) << "\r\n";
    for (const auto& ex : ui.spawn_random_excluded) out << "exclude=" << ex << "\r\n";
    out << "tree_fixed=" << (ui.tree_fixed_size ? "1" : "0") << "\r\n";
    out << "tree_h=" << ui.tree_last_h << "\r\n";
    out << "tree_ratio=" << ui.tree_last_ratio << "\r\n";
    out << "\r\n[ui]\r\n";
    out << ui.tool << "\r\n";
    out << (ui.show_spline_ends ? "1" : "0") << "\r\n";
    out << (ui.show_path_ends ? "1" : "0") << "\r\n";
    out << (ui.show_path_rails ? "1" : "0") << "\r\n";
    out << (ui.autofill_spline_ends ? "1" : "0") << "\r\n";
    out << ui.terrain_brush_mode << "\r\n";
    out << ui.terrain_brush_size_m << "\r\n";
    out << ui.terrain_brush_speed << "\r\n";
    out << ui.terrain_set_height << "\r\n";
    out << ui.terrain_ground_layer << "\r\n";
    out << (ui.spawn_stick_terrain ? "1" : "0") << "\r\n";
    out << (ui.spawn_on_meshes ? "1" : "0") << "\r\n";
    out << ui.editor_tile_radius << "\r\n";
    out << (ui.spawn_align_pitch_bank ? "1" : "0") << "\r\n";
    out << ui.editor_visual_radius_m << "\r\n";
    out << "\r\n[menu_steps]\r\n";
    for (const auto& [key, step] : ui.field_steps) {
        if (key.empty() || !(step > 0.f)) continue;
        out << key << '=' << step << "\r\n";
    }
    out.flush();
    const bool ok = static_cast<bool>(out);
    out.close();
    if (!ok) {
        std::filesystem::remove(tmp, ec);
        return false;
    }
    std::filesystem::rename(tmp, path, ec); // MoveFileEx(REPLACE_EXISTING) on MSVC
    if (ec) {
        // Fallback (e.g. AV holding the target): copy over it.
        ec.clear();
        omsi::fsutil::break_link(path); // copy-on-write workspace: never write through a link
        std::filesystem::copy_file(tmp, path, std::filesystem::copy_options::overwrite_existing, ec);
        std::error_code ec2;
        std::filesystem::remove(tmp, ec2);
        return !ec;
    }
    return true;
}

// The interface language until the user picks one: the one of Windows when the editor has it, English otherwise.
static int default_ui_language() {
    const int l = omsi::ui::i18n::lang_from_windows();
    return l >= 0 ? l : 1;
}

EditorUiSettings parse_editor_ui_doc(const cfg::CfgDocument& doc) {
    EditorUiSettings s{};
    s.language = default_ui_language();
    if (doc.contains("[ui]") && !cfg::cfg_section(doc, "[ui]").empty()) {
        const auto& v = cfg::cfg_section(doc, "[ui]")[0];
        if (!v.empty()) {
            try {
                s.tool = std::stoi(v[0]);
            } catch (...) {
            }
        }
        if (v.size() > 1) s.show_spline_ends = parse_cfg_bool(v[1], s.show_spline_ends);
        if (v.size() > 2) s.show_path_ends = parse_cfg_bool(v[2], s.show_path_ends);
        if (v.size() > 3) s.show_path_rails = parse_cfg_bool(v[3], s.show_path_rails);
        if (v.size() > 4) s.autofill_spline_ends = parse_cfg_bool(v[4], s.autofill_spline_ends);
        if (v.size() > 5) {
            try {
                s.terrain_brush_mode = std::stoi(v[5]);
            } catch (...) {
            }
        }
        if (v.size() > 6) {
            try {
                s.terrain_brush_size_m = std::stof(v[6]);
            } catch (...) {
            }
        }
        if (v.size() > 7) {
            try {
                s.terrain_brush_speed = std::stof(v[7]);
            } catch (...) {
            }
        }
        if (v.size() > 8) {
            try {
                s.terrain_set_height = std::stof(v[8]);
            } catch (...) {
            }
        }
        if (v.size() > 9) {
            try {
                s.terrain_ground_layer = std::stoi(v[9]);
            } catch (...) {
            }
        }
        if (v.size() > 10) s.spawn_stick_terrain = parse_cfg_bool(v[10], s.spawn_stick_terrain);
        if (v.size() > 11) s.spawn_on_meshes = parse_cfg_bool(v[11], s.spawn_on_meshes);
        if (v.size() > 12) {
            try {
                s.editor_tile_radius = std::stoi(v[12]);
            } catch (...) {
            }
        }
        if (v.size() > 13) s.spawn_align_pitch_bank = parse_cfg_bool(v[13], s.spawn_align_pitch_bank);
        if (v.size() > 14) {
            try {
                s.editor_visual_radius_m = std::stof(v[14]);
            } catch (...) {
            }
        }
    }
    if (doc.contains("[vista]")) {
        for (const auto& block : cfg::cfg_section(doc, "[vista]")) {
            for (const auto& line : block) {
                const auto eq = line.find('=');
                if (eq == std::string::npos || eq == 0) continue;
                apply_vista_kv(s, line.substr(0, eq), line.substr(eq + 1));
            }
        }
    }
    if (doc.contains("[spawn_random]")) {
        for (const auto& block : cfg::cfg_section(doc, "[spawn_random]")) {
            for (const auto& line : block) {
                const auto eq = line.find('=');
                if (eq == std::string::npos || eq == 0) continue;
                const std::string key = line.substr(0, eq);
                const std::string val = line.substr(eq + 1);
                if (key == "enabled") s.spawn_random = parse_cfg_bool(val, s.spawn_random);
                else if (key == "mode") {
                    try {
                        const int m = std::stoi(val);
                        s.spawn_random_mode = (m < 0) ? 0 : ((m > 2) ? 2 : m);
                    } catch (...) {
                    }
                } else if (key == "fav_cat") {
                    try {
                        s.spawn_random_fav_cat = (std::max)(0, std::stoi(val));
                    } catch (...) {
                    }
                } else if (key == "folder") {
                    s.spawn_random_folder = omsi::text_path(val);
                } else if (key == "exclude") {
                    if (!val.empty()) s.spawn_random_excluded.push_back(val);
                } else if (key == "tree_fixed") {
                    s.tree_fixed_size = parse_cfg_bool(val, s.tree_fixed_size);
                } else if (key == "tree_h" || key == "tree_ratio") {
                    try {
                        (key == "tree_h" ? s.tree_last_h : s.tree_last_ratio) = std::stof(val);
                    } catch (...) {
                    }
                }
            }
        }
    }
    if (doc.contains("[menu_steps]") && !cfg::cfg_section(doc, "[menu_steps]").empty()) {
        for (const auto& block : cfg::cfg_section(doc, "[menu_steps]")) {
            for (const auto& line : block) {
                const auto eq = line.find('=');
                if (eq == std::string::npos || eq == 0) continue;
                const std::string key = line.substr(0, eq);
                try {
                    const float step = std::stof(line.substr(eq + 1));
                    if (step > 0.f) s.field_steps[key] = step;
                } catch (...) {
                }
            }
        }
    }
    if (s.spawn_stick_terrain && s.spawn_on_meshes) s.spawn_on_meshes = false;
    if (s.editor_tile_radius < 1) s.editor_tile_radius = 1;
    if (s.editor_tile_radius > 20) s.editor_tile_radius = 20;
    if (s.editor_visual_radius_m < 0.f) s.editor_visual_radius_m = 0.f;
    if (s.editor_visual_radius_m > 0.f && s.editor_visual_radius_m < 50.f) s.editor_visual_radius_m = 50.f;
    if (s.editor_visual_radius_m > 2000.f) s.editor_visual_radius_m = 2000.f;
    if (!(s.min_screen_size_pct >= 0.f)) s.min_screen_size_pct = 0.f;
    if (s.min_screen_size_pct > 30.f) s.min_screen_size_pct = 30.f;
    if (s.tool < 0) s.tool = 0;
    if (s.tool > 8) s.tool = 8;
    if (s.terrain_brush_mode < 0) s.terrain_brush_mode = 0;
    if (s.terrain_brush_mode > 5) s.terrain_brush_mode = 5; // 5 = FitMesh (ImGui only)
    if (!(s.terrain_brush_speed > 0.f)) s.terrain_brush_speed = 3.f;
    if (s.terrain_brush_speed > 10.f) s.terrain_brush_speed = 10.f;
    if (!(s.union_ball_screen_pct > 0.f)) s.union_ball_screen_pct = 0.02f;
    if (s.union_ball_screen_pct > 0.1f) s.union_ball_screen_pct = 0.1f;
    if (!(s.grad_circle_screen_pct > 0.f)) s.grad_circle_screen_pct = 0.01f;
    if (s.grad_circle_screen_pct > 0.1f) s.grad_circle_screen_pct = 0.1f;
    if (!(s.place_feedback_volume >= 0.f)) s.place_feedback_volume = 70.f;
    if (s.place_feedback_volume > 100.f) s.place_feedback_volume = 100.f;
    if (s.sim_month < 1 || s.sim_month > 12) s.sim_month = 6;
    if (s.sim_day < 1 || s.sim_day > 31) s.sim_day = 21;
    if (s.sim_year < 1900 || s.sim_year > 2200) s.sim_year = 2026;
    if (!(s.time_speed >= 1.f) || s.time_speed > 3600.f) s.time_speed = 1.f;
    if (!(s.sim_hour >= 0.f) || s.sim_hour >= 24.f) s.sim_hour = 14.f;
    if (s.weather_id < 0 || s.weather_id > 5) s.weather_id = 0;
    if (s.shadow_map_size < 512u || s.shadow_map_size > 4096u) s.shadow_map_size = 2048u;
    return s;
}

} // namespace

EditorUiSettings load_editor_ui_settings(const std::filesystem::path& map_root) {
    const auto global_path = options::editor_ui_prefs_path();
    if (auto doc = cfg::load_cfg_file(global_path)) {
        log::info("editor UI prefs loaded (global): " + omsi::path_utf8(global_path));
        return parse_editor_ui_doc(*doc);
    }
    // Migrate once from legacy per-map .omsi_f4_editor.cfg.
    if (!map_root.empty()) {
        const auto legacy = editor_cfg_resolve_path(map_root);
        if (auto doc = cfg::load_cfg_file(legacy)) {
            auto s = parse_editor_ui_doc(*doc);
            if (write_editor_ui_cfg(global_path, s)) {
                log::info("editor UI prefs migrated map→global: " + omsi::path_utf8(legacy) + " → " +
                          omsi::path_utf8(global_path));
            }
            return s;
        }
    }
    EditorUiSettings first_run{};
    first_run.language = default_ui_language();
    return first_run;
}

bool save_editor_geo_settings(const std::filesystem::path& map_root, const EditorGeoSettings& s) {
    bool ok = false;
    for (const auto& root : editor_cfg_write_roots(map_root)) {
        ok = write_editor_geo_cfg(root, s) || ok;
    }
    // Global copy (providers + API keys) shared by every map.
    if (const auto groot = editor_geo_global_root(); !groot.empty()) ok = write_editor_geo_cfg(groot, s) || ok;
    return ok;
}

bool save_editor_ui_settings(const std::filesystem::path& /*map_root*/, const EditorUiSettings& ui) {
    if (omsi::g_ui_prefs_frozen) return true;
    static std::mutex mu; // (a worker writes them too)
    const std::lock_guard<std::mutex> one(mu);
    const auto path = options::editor_ui_prefs_path();
    const bool ok = write_editor_ui_cfg(path, ui);
    if (ok) log::info("editor UI prefs saved (global): " + omsi::path_utf8(path));
    else log::warn("editor UI prefs save failed: " + omsi::path_utf8(path));
    return ok;
}

bool write_terrain_heights(const std::filesystem::path& map_path, const std::vector<float>& heights) {
    if (omsi::vfs::write_blocked(map_path)) return false;
    const int n = 61 * 61;
    if (static_cast<int>(heights.size()) != n) return false;
    const auto path = std::filesystem::path(map_path).concat(".terrain");
    omsi::fsutil::break_link(path); // copy-on-write workspace: never write through a link
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    const std::uint32_t header = 60; // cells a side, as Omsi.exe writes it (openOMSI refuses a terrain of 0 cells: flat ground)
    out.write(reinterpret_cast<const char*>(&header), sizeof(header));
    out.write(reinterpret_cast<const char*>(heights.data()), static_cast<std::streamsize>(heights.size() * sizeof(float)));
    return static_cast<bool>(out);
}

bool update_global_groundtex(const std::filesystem::path& global_cfg, const std::filesystem::path& diffuse_rel,
                             const float scale) {
    if (global_cfg.empty()) return false;
    auto lines = cfg::read_cfg_lines(global_cfg);
    if (lines.empty()) return false;

    const std::string rel = omsi::path_text(diffuse_rel.generic_wstring());
    bool in_section = false;
    bool updated = false;
    for (std::size_t i = 0; i < lines.size(); ++i) {
        const auto& line = lines[i];
        if (line == "[groundtex]") {
            in_section = true;
            continue;
        }
        if (in_section && !line.empty() && line.front() == '[') break;
        if (in_section && !line.empty()) {
            lines[i] = rel;
            updated = true;
            break;
        }
    }
    if (!updated) {
        lines.push_back("[groundtex]");
        lines.push_back(rel);
        lines.push_back("");
        lines.push_back("");
        lines.push_back(std::to_string(static_cast<int>(scale)));
    }

    omsi::fsutil::break_link(global_cfg); // copy-on-write workspace: never write through a link
    std::ofstream out(global_cfg, std::ios::binary | std::ios::trunc); // (its lines end in \r\n already)
    if (!out) return false;
    for (std::size_t i = 0; i < lines.size(); ++i) {
        out << lines[i];
        if (i + 1 < lines.size()) out << "\r\n";
    }
    return true;
}

bool append_global_groundtex(const std::filesystem::path& global_cfg, const std::filesystem::path& diffuse_rel,
                             const float scale) {
    if (global_cfg.empty()) return false;
    auto lines = cfg::read_cfg_lines(global_cfg);
    lines.push_back("[groundtex]");
    lines.push_back(omsi::path_text(diffuse_rel.generic_wstring()));
    lines.push_back("");
    lines.push_back("");
    lines.push_back(std::to_string(static_cast<int>(scale)));
    omsi::fsutil::break_link(global_cfg); // copy-on-write workspace: never write through a link
    std::ofstream out(global_cfg, std::ios::binary | std::ios::trunc); // (its lines end in \r\n already)
    if (!out) return false;
    for (std::size_t i = 0; i < lines.size(); ++i) {
        out << lines[i];
        if (i + 1 < lines.size()) out << "\r\n";
    }
    return true;
}

bool write_global_groundtex(const std::filesystem::path& global_cfg, const int index, const std::string& main_tex,
                            const std::string& detail_tex, const int flag, const int main_rep, const int detail_rep) {
    if (global_cfg.empty()) return false;
    auto lines = cfg::read_cfg_lines(global_cfg);
    const std::vector<std::string> block = {"[groundtex]", main_tex, detail_tex, std::to_string(flag),
                                            std::to_string(main_rep), std::to_string(detail_rep)};
    bool done = false;
    if (index >= 0) {
        int found = -1;
        for (std::size_t i = 0; i < lines.size() && !done; ++i) {
            if (lines[i] != "[groundtex]") continue;
            if (++found != index) continue;
            std::size_t end = i + 1;
            while (end < lines.size() && (lines[end].empty() || lines[end].front() != '[')) ++end;
            lines.erase(lines.begin() + static_cast<std::ptrdiff_t>(i), lines.begin() + static_cast<std::ptrdiff_t>(end));
            lines.insert(lines.begin() + static_cast<std::ptrdiff_t>(i), block.begin(), block.end());
            lines.insert(lines.begin() + static_cast<std::ptrdiff_t>(i + block.size()), "");
            done = true;
        }
        if (!done) return false;
    } else {
        lines.push_back("");
        lines.insert(lines.end(), block.begin(), block.end());
        lines.push_back("");
    }
    omsi::fsutil::break_link(global_cfg); // copy-on-write workspace: never write through a link
    std::ofstream out(global_cfg, std::ios::binary | std::ios::trunc); // (its lines end in \r\n already)
    if (!out) return false;
    for (std::size_t i = 0; i < lines.size(); ++i) {
        out << lines[i];
        if (i + 1 < lines.size()) out << "\r\n";
    }
    return true;
}

bool delete_global_groundtex_at(const std::filesystem::path& global_cfg, const int index) {
    if (global_cfg.empty() || index < 0) return false;
    auto lines = cfg::read_cfg_lines(global_cfg);
    int found = -1;
    for (std::size_t i = 0; i < lines.size(); ++i) {
        if (lines[i] != "[groundtex]") continue;
        ++found;
        if (found != index) continue;
        std::size_t end = i + 1;
        while (end < lines.size() && (lines[end].empty() || lines[end].front() != '[')) ++end;
        lines.erase(lines.begin() + static_cast<std::ptrdiff_t>(i),
                    lines.begin() + static_cast<std::ptrdiff_t>(end));
        omsi::fsutil::break_link(global_cfg); // copy-on-write workspace: never write through a link
        std::ofstream out(global_cfg, std::ios::binary | std::ios::trunc); // (its lines end in \r\n already)
        if (!out) return false;
        for (std::size_t k = 0; k < lines.size(); ++k) {
            out << lines[k];
            if (k + 1 < lines.size()) out << "\r\n";
        }
        return true;
    }
    return false;
}

GeoJobResult download_tile_dtm(const std::string& api_key, const TileWgs84Bounds& bounds, const int dim,
                               std::vector<float>& out_heights) {
    GeoJobResult r{};
    if (api_key.empty()) {
        r.message = omsi::ui::i18n::tr_lit("API key vacia");
        return r;
    }
    if (dim < 2) {
        r.message = omsi::ui::i18n::tr_lit("dim invalida");
        return r;
    }

    struct Sample {
        double lat = 0.;
        double lon = 0.;
    };
    std::vector<Sample> samples;
    samples.reserve(static_cast<std::size_t>(dim * dim));
    for (int y = 0; y < dim; ++y) {
        const double fy = static_cast<double>(y) / static_cast<double>(dim - 1);
        const double lat = bounds.south + (bounds.north - bounds.south) * fy;
        for (int x = 0; x < dim; ++x) {
            const double fx = static_cast<double>(x) / static_cast<double>(dim - 1);
            const double lon = bounds.west + (bounds.east - bounds.west) * fx;
            samples.push_back({lat, lon});
        }
    }

    out_heights.assign(samples.size(), 0.f);
    constexpr std::size_t kBatch = 512;
    std::size_t idx = 0;
    while (idx < samples.size()) {
        const std::size_t end = (std::min)(idx + kBatch, samples.size());
        std::ostringstream q;
        q << "https://maps.googleapis.com/maps/api/elevation/json?locations=";
        for (std::size_t i = idx; i < end; ++i) {
            if (i > idx) q << '|';
            q << samples[i].lat << ',' << samples[i].lon;
        }
        q << "&key=" << api_key;
        const std::wstring url(q.str().begin(), q.str().end());
        const auto resp = http::http_get(url);
        if (resp.status != 200) {
            r.message = "Elevation HTTP " + std::to_string(resp.status);
            return r;
        }
        const auto vals = json_elevation_values(body_to_string(resp.body));
        if (vals.size() != end - idx) {
            r.message = omsi::ui::i18n::tr_lit("Elevation respuesta incompleta");
            return r;
        }
        for (std::size_t j = 0; j < vals.size(); ++j) out_heights[idx + j] = static_cast<float>(vals[j]);
        idx = end;
    }

    const float base = out_heights.front();
    for (auto& h : out_heights) h -= base;

    r.ok = true;
    r.message = "DTM OK puntos=" + std::to_string(out_heights.size()) + " base=" + std::to_string(base) + "m";
    return r;
}

GeoJobResult download_tile_aerial_google_static(const std::string& api_key, const TileWgs84Bounds& bounds,
                                                const int output_px, const std::filesystem::path& out_jpg) {
    GeoJobResult r{};
    if (api_key.empty()) {
        r.message = aerial_key_missing(SatelliteProvider::GoogleStaticMaps);
        return r;
    }
    if (!wgs84_bounds_sane(bounds)) {
        r.message = omsi::ui::i18n::tr_lit("Bounds WGS84 invalidos");
        return r;
    }
    // the closest level whose square of this tile still fits one picture (640 px, twice as dense): that square, no more
    const double lon = (bounds.west + bounds.east) * 0.5;
    int z = 21;
    double span = 0.;
    for (; z > 1; --z)
        if (span = std::abs(mercator_pixel_x(bounds.east, z) - mercator_pixel_x(bounds.west, z)); span <= 640.5) break;
    const int side = (std::max)(16, static_cast<int>(std::lround(span)));
    const double mid_y = (mercator_pixel_y(bounds.south, 0) + mercator_pixel_y(bounds.north, 0)) * 0.5 / 256.0;
    const double lat = std::atan(std::sinh(kPi * (1.0 - 2.0 * mid_y))) * 180.0 / kPi;
    std::ostringstream q;
    q << std::fixed << std::setprecision(7);
    q << "https://maps.googleapis.com/maps/api/staticmap?maptype=satellite&scale=2&size=" << side << "x" << side << "&center=" << lat << "," << lon
      << "&zoom=" << z << "&key=" << api_key;
    const auto resp = http::http_get(omsi::utf8_to_wide(q.str()));
    if (resp.status != 200 || resp.body.empty()) {
        r.message = aerial_refusal(SatelliteProvider::GoogleStaticMaps, resp.status);
        return r;
    }
    std::vector<std::uint8_t> rgb;
    UINT w = 0, h = 0;
    if (!decode_image_rgb(resp.body, rgb, w, h)) {
        r.message = omsi::ui::i18n::tr_lit("Google Static: imagen invalida");
        return r;
    }
    std::vector<std::uint8_t> out_rgb;
    resize_bilinear_bgr(rgb, static_cast<int>(w), static_cast<int>(h), out_rgb, output_px, output_px);
    std::filesystem::create_directories(out_jpg.parent_path());
    if (!write_jpeg_rgb(out_jpg, output_px, output_px, out_rgb)) {
        r.message = omsi::ui::i18n::tr_lit("Error escribiendo JPEG");
        return r;
    }
    r.ok = true;
    r.output_path = out_jpg;
    r.message = "Google Static Maps " + std::to_string(output_px) + "px z=" + std::to_string(z);
    return r;
}

GeoJobResult download_tile_aerial(const EditorGeoSettings& geo, const bool world_coordinates, const std::int32_t grid_x, const std::int32_t grid_y,
                                  const TileWgs84Bounds& bounds, const float tile_size_m, const std::filesystem::path& out_jpg) {
    struct Com { // (it runs on a thread of its own, and reading pictures needs it)
        bool on = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
        ~Com() {
            if (on) CoUninitialize();
        }
    } com;
    const auto p = aerial_or_default(geo.satellite_provider);
    const std::string key = clean_aerial_key(aerial_key_of(geo, p));
    const int px = effective_aerial_download_px(p, geo.aerial_resolution_pos, geo.editor_link_aerial, (bounds.south + bounds.north) * 0.5, tile_metric_size_from_bounds(bounds));
    if (p == SatelliteProvider::OmsiLinkAerial || p == SatelliteProvider::GcmodsGoogle) {
        if (!world_coordinates) {
            GeoJobResult r{};
            r.message = omsi::ui::i18n::tr_lit("Ese enlace sólo sirve en mapas con coordenadas reales");
            return r;
        }
        std::string link = p == SatelliteProvider::GcmodsGoogle ? gcmods_google_satellite_link() : geo.editor_link_aerial;
        if (link.empty()) link = gcmods_bing_satellite_link();
        return download_tile_aerial_omsi(link, grid_x, grid_y, geo.aerial_resolution_pos, out_jpg, key);
    }
    if (p == SatelliteProvider::GoogleStaticMaps) return download_tile_aerial_google_static(key, bounds, px, out_jpg);
    return download_tile_aerial_satellite(p, bounds, tile_size_m, px, out_jpg, key, geo.custom_aerial_url);
}

namespace {

bool parse_esri_ascii_grid(const std::string& text, const int dim, std::vector<float>& out_heights) {
    std::istringstream in(text);
    std::string key;
    int ncols = 0;
    int nrows = 0;
    double nodata = -9999.0;
    while (in >> key) {
        if (key == "ncols") {
            in >> ncols;
        } else if (key == "nrows") {
            in >> nrows;
        } else if (key == "NODATA_value" || key == "nodata_value") {
            in >> nodata;
        } else if (key == "cellsize" || key == "xllcorner" || key == "yllcorner" || key == "xllcenter" ||
                   key == "yllcenter") {
            double skip = 0.;
            in >> skip;
        } else {
            break;
        }
    }
    if (ncols != dim || nrows != dim) return false;
    out_heights.assign(static_cast<std::size_t>(dim * dim), 0.f);
    for (int row = 0; row < dim; ++row) {
        for (int col = 0; col < dim; ++col) {
            double v = nodata;
            if (!(in >> v)) return false;
            if (std::fabs(v - nodata) < 1e-3 || std::isnan(v)) v = 0.0;
            out_heights[static_cast<std::size_t>(row) * static_cast<std::size_t>(dim) + static_cast<std::size_t>(col)] =
                static_cast<float>(v);
        }
    }
    return static_cast<bool>(in);
}

GeoJobResult download_opentopodata_dataset(const char* dataset, const TileWgs84Bounds& bounds, const int dim,
                                           std::vector<float>& out_heights) {
    GeoJobResult r{};
    struct Sample {
        double lat = 0.;
        double lon = 0.;
    };
    std::vector<Sample> samples;
    samples.reserve(static_cast<std::size_t>(dim * dim));
    for (int y = 0; y < dim; ++y) {
        const double fy = static_cast<double>(y) / static_cast<double>(dim - 1);
        const double lat = bounds.south + (bounds.north - bounds.south) * fy;
        for (int x = 0; x < dim; ++x) {
            const double fx = static_cast<double>(x) / static_cast<double>(dim - 1);
            const double lon = bounds.west + (bounds.east - bounds.west) * fx;
            samples.push_back({lat, lon});
        }
    }
    out_heights.assign(samples.size(), 0.f);
    std::size_t idx = 0;
    while (idx < samples.size()) {
        const std::size_t end = (std::min)(idx + static_cast<std::size_t>(100), samples.size());
        std::ostringstream q;
        q << "https://api.opentopodata.org/v1/" << dataset << "?locations=" << std::fixed;
        for (std::size_t i = idx; i < end; ++i) {
            if (i > idx) q << '|';
            q << samples[i].lat << ',' << samples[i].lon;
        }
        const std::wstring url(q.str().begin(), q.str().end());
        const auto resp = http::http_get(url);
        if (resp.status != 200) {
            r.message = std::string("OpenTopoData HTTP ") + std::to_string(resp.status);
            return r;
        }
        const auto vals = json_elevation_values(body_to_string(resp.body));
        if (vals.size() != end - idx) {
            r.message = omsi::ui::i18n::tr_lit("OpenTopoData respuesta incompleta");
            return r;
        }
        for (std::size_t j = 0; j < vals.size(); ++j) out_heights[idx + j] = static_cast<float>(vals[j]);
        idx = end;
        if (idx < samples.size()) std::this_thread::sleep_for(std::chrono::milliseconds(1100));
    }
    fill_nan_heights(out_heights, dim);
    float base = out_heights.front();
    for (float h : out_heights)
        if (!std::isnan(h)) {
            base = h;
            break;
        }
    for (auto& h : out_heights) h -= base;
    r.ok = true;
    r.message = std::string("OpenTopoData ") + dataset + " OK base=" + std::to_string(base) + "m";
    return r;
}

} // namespace

GeoJobResult download_tile_dtm_srtm3(const TileWgs84Bounds& bounds, const int dim, std::vector<float>& out_heights) {
    if (dim < 2) {
        GeoJobResult r{};
        r.message = omsi::ui::i18n::tr_lit("dim invalida");
        return r;
    }
    return download_opentopodata_dataset("srtm30m", bounds, dim, out_heights);
}

GeoJobResult download_tile_dtm_geoportal_pl(const TileWgs84Bounds& bounds, const int dim,
                                            std::vector<float>& out_heights) {
    GeoJobResult r{};
    if (dim < 2) {
        r.message = omsi::ui::i18n::tr_lit("dim invalida");
        return r;
    }
    if (!bounds_in_poland(bounds)) {
        r.message = omsi::ui::i18n::tr_lit("Geoportal NMT: solo Polonia (lat 49-55, lon 14-24.5)");
        return r;
    }
    const char* coverages[] = {"NMT-PL-EVRF2007-NH", "NMT-PL-KRON86-NH"};
    for (const char* coverage : coverages) {
        std::ostringstream q;
        q << std::fixed;
        q << "https://mapy.geoportal.gov.pl/wss/service/PZGIK/NMT/GRID1/WCS/DigitalTerrainModel"
          << "?SERVICE=WCS&VERSION=1.0.0&REQUEST=GetCoverage&COVERAGE=" << coverage << "&CRS=EPSG:4326&BBOX="
          << bounds.west << "," << bounds.south << "," << bounds.east << "," << bounds.north << "&WIDTH=" << dim
          << "&HEIGHT=" << dim << "&FORMAT=ArcGrid";
        const std::wstring url(q.str().begin(), q.str().end());
        const auto resp = http::http_get(url);
        if (resp.status != 200 || resp.body.empty()) continue;
        std::vector<float> parsed;
        if (!parse_esri_ascii_grid(body_to_string(resp.body), dim, parsed)) continue;
        out_heights = std::move(parsed);
        const float base = out_heights.front();
        for (auto& h : out_heights) h -= base;
        r.ok = true;
        r.message = std::string("Geoportal NMT WCS ") + coverage + " base=" + std::to_string(base) + "m";
        return r;
    }
    r.message = omsi::ui::i18n::tr_lit("Geoportal NMT WCS fallo — prueba OpenTopoData fuera de PL");
    return r;
}

GeoJobResult download_tile_dtm_terrarium(const TileWgs84Bounds& bounds, const int dim,
                                         std::vector<float>& out_heights) {
    GeoJobResult r{};
    const HRESULT co_hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    struct CoScope {
        bool active = false;
        ~CoScope() {
            if (active) CoUninitialize();
        }
    } co_scope;
    co_scope.active = SUCCEEDED(co_hr);
    if (dim < 2) {
        r.message = omsi::ui::i18n::tr_lit("dim invalida");
        return r;
    }
    // ~30 m DEM ≈ z15 for a 300–600 m OMSI tile (z14 is ~5 m/px at Berlin).
    int z = 15;
    for (; z < 16; ++z) {
        const double span = std::abs(mercator_pixel_x(bounds.east, z) - mercator_pixel_x(bounds.west, z));
        if (span >= 256.0) break;
    }
    int x0 = 0, x1 = 0, y0 = 0, y1 = 0;
    for (;;) {
        const TileXY t0 = latlon_to_tile(bounds.south, bounds.west, z);
        const TileXY t1 = latlon_to_tile(bounds.north, bounds.east, z);
        x0 = (std::min)(t0.x, t1.x);
        x1 = (std::max)(t0.x, t1.x);
        y0 = (std::min)(t0.y, t1.y);
        y1 = (std::max)(t0.y, t1.y);
        const int nx = x1 - x0 + 1;
        const int ny = y1 - y0 + 1;
        if (nx > 0 && ny > 0 && static_cast<std::int64_t>(nx) * ny <= 64) break;
        if (z <= 10) break;
        --z;
    }
    const int tw = (x1 - x0 + 1) * 256;
    const int th = (y1 - y0 + 1) * 256;
    std::vector<std::uint8_t> mosaic(static_cast<std::size_t>(tw) * static_cast<std::size_t>(th) * 3, 0);
    int got = 0;
    const char* hosts[] = {"https://elevation-tiles-prod.s3.amazonaws.com/terrarium/",
                           "https://s3.amazonaws.com/elevation-tiles-prod/terrarium/"};
    for (int ty = y0; ty <= y1; ++ty) {
        for (int tx = x0; tx <= x1; ++tx) {
            bool tile_ok = false;
            for (const char* host : hosts) {
                std::ostringstream q;
                q << host << z << '/' << tx << '/' << ty << ".png";
                const std::string url8 = q.str();
                const std::wstring url(url8.begin(), url8.end());
                const auto resp = http::http_get(url);
                if (resp.status != 200 || resp.body.empty()) continue;
                std::vector<std::uint8_t> rgb;
                UINT w = 0, h = 0;
                if (!decode_image_rgb(resp.body, rgb, w, h)) continue;
                blit_bgr(mosaic, tw, th, (tx - x0) * 256, (ty - y0) * 256, rgb, static_cast<int>(w),
                         static_cast<int>(h));
                ++got;
                tile_ok = true;
                break;
            }
            (void)tile_ok;
        }
    }
    if (got == 0) {
        r.message = omsi::ui::i18n::tr_lit("Terrarium: sin tiles (red / S3)");
        return r;
    }
    std::vector<std::uint8_t> cropped;
    int crop_w = tw, crop_h = th;
    if (!crop_mosaic_to_bounds(mosaic, tw, th, x0, y0, z, bounds, cropped, crop_w, crop_h, 256)) {
        cropped = mosaic;
        crop_w = tw;
        crop_h = th;
    }
    out_heights.assign(static_cast<std::size_t>(dim * dim), 0.f);
    for (int y = 0; y < dim; ++y) {
        const double fy = 1.0 - static_cast<double>(y) / static_cast<double>(dim - 1); // (row 0 = south, as .terrain; the picture is north up)
        const int sy = (std::min)(crop_h - 1, static_cast<int>(fy * (crop_h - 1) + 0.5));
        for (int x = 0; x < dim; ++x) {
            const double fx = static_cast<double>(x) / static_cast<double>(dim - 1);
            const int sx = (std::min)(crop_w - 1, static_cast<int>(fx * (crop_w - 1) + 0.5));
            const std::size_t i = (static_cast<std::size_t>(sy) * static_cast<std::size_t>(crop_w) +
                                   static_cast<std::size_t>(sx)) *
                                  3u;
            // WIC decode is BGR: B,G,R. Terrarium: h = R*256 + G + B/256 - 32768.
            const float B = static_cast<float>(cropped[i + 0]);
            const float G = static_cast<float>(cropped[i + 1]);
            const float R = static_cast<float>(cropped[i + 2]);
            out_heights[static_cast<std::size_t>(y) * static_cast<std::size_t>(dim) +
                        static_cast<std::size_t>(x)] = R * 256.f + G + B / 256.f - 32768.f;
        }
    }
    // (points nobody has measured are -32768 m in it, and so is a picture that did not come: Mapterhorn's then, else the
    //  height beside them)
    if (std::any_of(out_heights.begin(), out_heights.end(), [](float h) { return routegen::no_height(h); })) {
        std::vector<float> theirs;
        auto other = download_tile_dtm_mapterhorn(bounds, dim, theirs);
        if (other.ok && std::none_of(theirs.begin(), theirs.end(), [](float h) { return routegen::no_height(h); })) {
            out_heights = std::move(theirs);
            return other;
        }
        std::map<std::pair<int, int>, routegen::HeightGrid> m;
        auto& g = m[{0, 0}];
        g.n = dim, g.z = out_heights;
        if (std::all_of(g.z.begin(), g.z.end(), [](float h) { return routegen::no_height(h); })) {
            r.message = omsi::ui::i18n::tr_lit("Terrarium: sin tiles (red / S3)");
            return r;
        }
        (void)routegen::fill_nothing(m);
        out_heights = std::move(g.z);
    }
    r.ok = true;
    r.message = "Terrarium z=" + std::to_string(z) + " tiles=" + std::to_string(got) +
                " z0=" + std::to_string(out_heights.front()) + "m";
    return r;
}

GeoJobResult download_tile_dtm_mapterhorn(const TileWgs84Bounds& bounds, const int dim,
                                          std::vector<float>& out_heights) {
    // Same Terrarium decode as AWS; tiles are 512² WebP from tiles.mapterhorn.com.
    GeoJobResult r{};
    const HRESULT co_hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    struct CoScope {
        bool active = false;
        ~CoScope() {
            if (active) CoUninitialize();
        }
    } co_scope;
    co_scope.active = SUCCEEDED(co_hr);
    if (dim < 2) {
        r.message = omsi::ui::i18n::tr_lit("dim invalida");
        return r;
    }
    constexpr int kTile = 512;
    int z = 14;
    for (; z < 16; ++z) {
        const double span = std::abs(mercator_pixel_x(bounds.east, z) - mercator_pixel_x(bounds.west, z));
        if (span >= static_cast<double>(kTile)) break;
    }
    int x0 = 0, x1 = 0, y0 = 0, y1 = 0;
    for (;;) {
        const TileXY t0 = latlon_to_tile(bounds.south, bounds.west, z);
        const TileXY t1 = latlon_to_tile(bounds.north, bounds.east, z);
        x0 = (std::min)(t0.x, t1.x);
        x1 = (std::max)(t0.x, t1.x);
        y0 = (std::min)(t0.y, t1.y);
        y1 = (std::max)(t0.y, t1.y);
        const int nx = x1 - x0 + 1;
        const int ny = y1 - y0 + 1;
        if (nx > 0 && ny > 0 && static_cast<std::int64_t>(nx) * ny <= 36) break;
        if (z <= 10) break;
        --z;
    }
    const int tw = (x1 - x0 + 1) * kTile;
    const int th = (y1 - y0 + 1) * kTile;
    std::vector<std::uint8_t> mosaic(static_cast<std::size_t>(tw) * static_cast<std::size_t>(th) * 3, 0);
    int got = 0;
    for (int ty = y0; ty <= y1; ++ty) {
        for (int tx = x0; tx <= x1; ++tx) {
            std::ostringstream q;
            q << "https://tiles.mapterhorn.com/" << z << '/' << tx << '/' << ty << ".webp";
            const std::string url8 = q.str();
            const std::wstring url(url8.begin(), url8.end());
            const auto resp = http::http_get(url);
            if (resp.status != 200 || resp.body.empty()) continue;
            std::vector<std::uint8_t> rgb;
            UINT w = 0, h = 0;
            if (!decode_image_rgb(resp.body, rgb, w, h)) continue;
            blit_bgr(mosaic, tw, th, (tx - x0) * kTile, (ty - y0) * kTile, rgb, static_cast<int>(w),
                     static_cast<int>(h));
            ++got;
        }
    }
    if (got == 0) {
        r.message = omsi::ui::i18n::tr_lit("Mapterhorn: sin tiles (red / webp)");
        return r;
    }
    std::vector<std::uint8_t> cropped;
    int crop_w = tw, crop_h = th;
    if (!crop_mosaic_to_bounds(mosaic, tw, th, x0, y0, z, bounds, cropped, crop_w, crop_h, kTile)) {
        cropped = mosaic;
        crop_w = tw;
        crop_h = th;
    }
    out_heights.assign(static_cast<std::size_t>(dim * dim), 0.f);
    for (int y = 0; y < dim; ++y) {
        const double fy = 1.0 - static_cast<double>(y) / static_cast<double>(dim - 1); // (row 0 = south, as .terrain; the picture is north up)
        const int sy = (std::min)(crop_h - 1, static_cast<int>(fy * (crop_h - 1) + 0.5));
        for (int x = 0; x < dim; ++x) {
            const double fx = static_cast<double>(x) / static_cast<double>(dim - 1);
            const int sx = (std::min)(crop_w - 1, static_cast<int>(fx * (crop_w - 1) + 0.5));
            const std::size_t i = (static_cast<std::size_t>(sy) * static_cast<std::size_t>(crop_w) +
                                   static_cast<std::size_t>(sx)) *
                                  3u;
            const float B = static_cast<float>(cropped[i + 0]);
            const float G = static_cast<float>(cropped[i + 1]);
            const float R = static_cast<float>(cropped[i + 2]);
            out_heights[static_cast<std::size_t>(y) * static_cast<std::size_t>(dim) +
                        static_cast<std::size_t>(x)] = R * 256.f + G + B / 256.f - 32768.f;
        }
    }
    r.ok = true;
    r.message = "Mapterhorn z=" + std::to_string(z) + " tiles=" + std::to_string(got) +
                " z0=" + std::to_string(out_heights.front()) + "m";
    return r;
}

GeoJobResult download_tile_dtm_openmeteo(const TileWgs84Bounds& bounds, const int dim,
                                         std::vector<float>& out_heights) {
    GeoJobResult r{};
    if (dim < 2) {
        r.message = omsi::ui::i18n::tr_lit("dim invalida");
        return r;
    }
    if (!wgs84_bounds_sane(bounds)) {
        r.message = omsi::ui::i18n::tr_lit("Bounds WGS84 invalidos — revisa ref lat/lon");
        return r;
    }
    struct Sample {
        double lat = 0.;
        double lon = 0.;
    };
    std::vector<Sample> samples;
    samples.reserve(static_cast<std::size_t>(dim * dim));
    for (int y = 0; y < dim; ++y) {
        const double fy = static_cast<double>(y) / static_cast<double>(dim - 1);
        const double lat = bounds.south + (bounds.north - bounds.south) * fy;
        for (int x = 0; x < dim; ++x) {
            const double fx = static_cast<double>(x) / static_cast<double>(dim - 1);
            const double lon = bounds.west + (bounds.east - bounds.west) * fx;
            samples.push_back({lat, lon});
        }
    }
    out_heights.assign(samples.size(), 0.f);
    constexpr std::size_t kBatch = 80;
    struct ElevBatch {
        std::size_t idx = 0;
        std::size_t end = 0;
        std::vector<double> vals;
        int status = 0;
        bool ok = false;
    };
    std::vector<ElevBatch> batches;
    for (std::size_t idx = 0; idx < samples.size(); idx += kBatch) {
        ElevBatch b;
        b.idx = idx;
        b.end = (std::min)(idx + kBatch, samples.size());
        batches.push_back(std::move(b));
    }
    const unsigned hw = std::thread::hardware_concurrency();
    const unsigned n_workers =
        (std::min)(16u, (std::max)(4u, hw == 0 ? 8u : hw * 2u));
    std::atomic<std::size_t> next_job{0};
    std::vector<std::thread> pool;
    pool.reserve(n_workers);
    for (unsigned wi = 0; wi < n_workers; ++wi) {
        pool.emplace_back([&]() {
            for (;;) {
                const std::size_t bi = next_job.fetch_add(1, std::memory_order_relaxed);
                if (bi >= batches.size()) break;
                auto& b = batches[bi];
                std::ostringstream latq;
                std::ostringstream lonq;
                latq << std::fixed;
                lonq << std::fixed;
                for (std::size_t i = b.idx; i < b.end; ++i) {
                    if (i > b.idx) {
                        latq << ',';
                        lonq << ',';
                    }
                    latq << samples[i].lat;
                    lonq << samples[i].lon;
                }
                std::ostringstream q;
                q << "https://api.open-meteo.com/v1/elevation?latitude=" << latq.str()
                  << "&longitude=" << lonq.str();
                const std::string url8 = q.str();
                const std::wstring url(url8.begin(), url8.end());
                const auto resp = http::http_get(url);
                b.status = resp.status;
                if (resp.status == 200) {
                    b.vals = json_elevation_array(body_to_string(resp.body));
                    b.ok = (b.vals.size() == b.end - b.idx);
                }
            }
        });
    }
    for (auto& t : pool) t.join();
    for (const auto& b : batches) {
        if (!b.ok) {
            r.message = b.status != 200 ? ("Open-Meteo HTTP " + std::to_string(b.status))
                                        : omsi::ui::i18n::tr_lit("Open-Meteo respuesta incompleta");
            return r;
        }
        for (std::size_t j = 0; j < b.vals.size(); ++j)
            out_heights[b.idx + j] = static_cast<float>(b.vals[j]);
    }
    fill_nan_heights(out_heights, dim);
    r.ok = true;
    r.message = "Open-Meteo GLO-90 OK puntos=" + std::to_string(out_heights.size()) +
                " z0=" + std::to_string(out_heights.front()) + "m parallel=" + std::to_string(n_workers);
    return r;
}

GeoJobResult download_tile_dtm_open_elevation(const TileWgs84Bounds& bounds, const int dim,
                                              std::vector<float>& out_heights) {
    GeoJobResult r{};
    if (dim < 2) {
        r.message = omsi::ui::i18n::tr_lit("dim invalida");
        return r;
    }
    if (!wgs84_bounds_sane(bounds)) {
        r.message = omsi::ui::i18n::tr_lit("Bounds WGS84 invalidos — revisa ref lat/lon");
        return r;
    }
    struct Sample {
        double lat = 0.;
        double lon = 0.;
    };
    std::vector<Sample> samples;
    samples.reserve(static_cast<std::size_t>(dim * dim));
    for (int y = 0; y < dim; ++y) {
        const double fy = static_cast<double>(y) / static_cast<double>(dim - 1);
        const double lat = bounds.south + (bounds.north - bounds.south) * fy;
        for (int x = 0; x < dim; ++x) {
            const double fx = static_cast<double>(x) / static_cast<double>(dim - 1);
            const double lon = bounds.west + (bounds.east - bounds.west) * fx;
            samples.push_back({lat, lon});
        }
    }
    out_heights.assign(samples.size(), 0.f);
    constexpr std::size_t kBatch = 80;
    struct ElevBatch {
        std::size_t idx = 0;
        std::size_t end = 0;
        std::vector<double> vals;
        int status = 0;
        bool ok = false;
    };
    std::vector<ElevBatch> batches;
    for (std::size_t idx = 0; idx < samples.size(); idx += kBatch) {
        ElevBatch b;
        b.idx = idx;
        b.end = (std::min)(idx + kBatch, samples.size());
        batches.push_back(std::move(b));
    }
    const unsigned hw = std::thread::hardware_concurrency();
    const unsigned n_workers =
        (std::min)(12u, (std::max)(4u, hw == 0 ? 6u : hw));
    std::atomic<std::size_t> next_job{0};
    std::vector<std::thread> pool;
    pool.reserve(n_workers);
    for (unsigned wi = 0; wi < n_workers; ++wi) {
        pool.emplace_back([&]() {
            for (;;) {
                const std::size_t bi = next_job.fetch_add(1, std::memory_order_relaxed);
                if (bi >= batches.size()) break;
                auto& b = batches[bi];
                std::ostringstream body;
                body << std::fixed << "{\"locations\":[";
                for (std::size_t i = b.idx; i < b.end; ++i) {
                    if (i > b.idx) body << ',';
                    body << "{\"latitude\":" << samples[i].lat << ",\"longitude\":" << samples[i].lon << '}';
                }
                body << "]}";
                const auto resp = http::http_post_json(L"https://api.open-elevation.com/api/v1/lookup", body.str());
                b.status = resp.status;
                if (resp.status == 200) {
                    b.vals = json_elevation_values(body_to_string(resp.body));
                    b.ok = (b.vals.size() == b.end - b.idx);
                }
            }
        });
    }
    for (auto& t : pool) t.join();
    for (const auto& b : batches) {
        if (!b.ok) {
            r.message = b.status != 200 ? ("Open-Elevation HTTP " + std::to_string(b.status))
                                        : omsi::ui::i18n::tr_lit("Open-Elevation respuesta incompleta");
            return r;
        }
        for (std::size_t j = 0; j < b.vals.size(); ++j)
            out_heights[b.idx + j] = static_cast<float>(b.vals[j]);
    }
    fill_nan_heights(out_heights, dim);
    r.ok = true;
    r.message = "Open-Elevation OK puntos=" + std::to_string(out_heights.size()) +
                " z0=" + std::to_string(out_heights.front()) + "m parallel=" + std::to_string(n_workers);
    return r;
}

GeoJobResult download_tile_dtm_with_fallback(const ElevationProvider provider, const std::string& google_key,
                                             const TileWgs84Bounds& bounds, const int dim,
                                             std::vector<float>& out_heights) {
    auto try_one = [&](ElevationProvider p) -> GeoJobResult {
        switch (p) {
        case ElevationProvider::OpenTopoData:
            return download_tile_dtm_opentopodata(bounds, dim, out_heights);
        case ElevationProvider::NasaSrtm3:
            return download_tile_dtm_srtm3(bounds, dim, out_heights);
        case ElevationProvider::GeoportalPlNmt:
            return download_tile_dtm_geoportal_pl(bounds, dim, out_heights);
        case ElevationProvider::Terrarium:
            return download_tile_dtm_terrarium(bounds, dim, out_heights);
        case ElevationProvider::Mapterhorn:
            return download_tile_dtm_mapterhorn(bounds, dim, out_heights);
        case ElevationProvider::OpenMeteo:
            return download_tile_dtm_openmeteo(bounds, dim, out_heights);
        case ElevationProvider::OpenElevation:
            return download_tile_dtm_open_elevation(bounds, dim, out_heights);
        case ElevationProvider::CopernicusGlo30:
            return download_tile_dtm_copernicus_glo30(bounds, dim, out_heights);
        case ElevationProvider::Fabdem:
            return download_tile_dtm_fabdem(bounds, dim, out_heights);
        case ElevationProvider::Google:
            if (google_key.empty()) {
                GeoJobResult miss{};
                miss.message = omsi::ui::i18n::tr_lit("Google Elevation: sin API key");
                return miss;
            }
            return download_tile_dtm(google_key, bounds, dim, out_heights);
        }
        GeoJobResult unk{};
        unk.message = omsi::ui::i18n::tr_lit("proveedor DTM desconocido");
        return unk;
    };

    GeoJobResult r = try_one(provider);
    if (r.ok) return r;
    const std::string first = r.message;
    const ElevationProvider chain[] = {ElevationProvider::Fabdem, ElevationProvider::CopernicusGlo30,
                                       ElevationProvider::OpenMeteo, ElevationProvider::OpenTopoData,
                                       ElevationProvider::Terrarium, ElevationProvider::Mapterhorn,
                                       ElevationProvider::OpenElevation};
    for (const auto p : chain) {
        if (p == provider) continue;
        r = try_one(p);
        if (r.ok) {
            r.message += " (fallback; " + first + ")";
            return r;
        }
    }
    r.message = first + omsi::ui::i18n::tr_lit(" | fallbacks Open-Meteo/Open-Elevation/OpenTopo/Terrarium fallaron");
    return r;
}

GeoJobResult import_heightmap_file(const std::filesystem::path& path, const int dim,
                                   std::vector<float>& out_heights) {
    GeoJobResult r{};
    const HRESULT co_hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    struct CoScope {
        bool active = false;
        ~CoScope() {
            if (active) CoUninitialize();
        }
    } co_scope;
    co_scope.active = SUCCEEDED(co_hr);
    if (dim < 2 || path.empty()) {
        r.message = omsi::ui::i18n::tr_lit("path/dim invalida");
        return r;
    }
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        r.message = omsi::ui::i18n::tr_lit("no se pudo abrir ") + omsi::path_utf8(path.filename());
        return r;
    }
    std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (bytes.empty()) {
        r.message = omsi::ui::i18n::tr_lit("archivo vacio");
        return r;
    }
    std::vector<std::uint8_t> rgb;
    UINT w = 0, h = 0;
    if (!decode_image_rgb(bytes, rgb, w, h) || w < 2 || h < 2) {
        r.message = omsi::ui::i18n::tr_lit("WIC no pudo leer DEM (TIFF/PNG/BMP)");
        return r;
    }
    out_heights.assign(static_cast<std::size_t>(dim * dim), 0.f);
    // Detect Terrarium-looking range vs plain grayscale luminance.
    bool looks_terrarium = false;
    {
        float min_h = 1.e9f, max_h = -1.e9f;
        for (UINT i = 0; i < (std::min)(w * h, 64u); ++i) {
            const float B = rgb[i * 3 + 0], G = rgb[i * 3 + 1], R = rgb[i * 3 + 2];
            const float th = R * 256.f + G + B / 256.f - 32768.f;
            min_h = (std::min)(min_h, th);
            max_h = (std::max)(max_h, th);
        }
        looks_terrarium = max_h - min_h > 5.f && min_h > -500.f && max_h < 9000.f &&
                          (rgb[2] != rgb[1] || rgb[1] != rgb[0]);
    }
    for (int y = 0; y < dim; ++y) {
        const int sy = (std::min)(static_cast<int>(h) - 1,
                                  static_cast<int>(static_cast<double>(y) / (dim - 1) * (h - 1) + 0.5));
        for (int x = 0; x < dim; ++x) {
            const int sx = (std::min)(static_cast<int>(w) - 1,
                                      static_cast<int>(static_cast<double>(x) / (dim - 1) * (w - 1) + 0.5));
            const std::size_t i =
                (static_cast<std::size_t>(sy) * w + static_cast<std::size_t>(sx)) * 3u;
            float hv = 0.f;
            if (looks_terrarium) {
                const float B = rgb[i], G = rgb[i + 1], R = rgb[i + 2];
                hv = R * 256.f + G + B / 256.f - 32768.f;
            } else {
                hv = (0.114f * rgb[i] + 0.587f * rgb[i + 1] + 0.299f * rgb[i + 2]) / 255.f * 100.f;
            }
            out_heights[static_cast<std::size_t>(y) * static_cast<std::size_t>(dim) +
                        static_cast<std::size_t>(x)] = hv;
        }
    }
    float base = out_heights.front();
    for (auto& hv : out_heights) hv -= base;
    r.ok = true;
    r.message = std::string(omsi::ui::i18n::tr_lit("DEM import ")) + omsi::path_utf8(path.filename()) + " " + std::to_string(w) + "x" +
                std::to_string(h) + (looks_terrarium ? " (terrarium)" : " (luma→m)");
    return r;
}
