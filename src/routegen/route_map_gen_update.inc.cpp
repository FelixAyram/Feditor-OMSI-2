// Part of route_map_gen.cpp: a map made again in place (map_update.hpp).

namespace {

constexpr const char* kUpdateMark = "feditor_actualizar.txt";
constexpr const char* kUpdateDir = "actualizar_";

struct Update {
    fs::path root, live, stage, made; // made: the new folder
    std::string lib, old_lib;
    std::int32_t first = 1, next = 1; // the new one's numbers
};
std::mutex g_upd_mu;
std::optional<Options> g_upd;
std::optional<Update> g_upd_made;
fs::path g_upd_open;
std::atomic<bool> g_upd_last{false};

fs::path previous_dir(const fs::path& live) { return map::feditor_data_dir(live.parent_path().parent_path()) / "anterior" / live.filename(); }

std::uintmax_t bytes_in(const fs::path& p) {
    std::error_code ec;
    if (fs::is_regular_file(p, ec)) return fs::file_size(p, ec);
    return map::elsewhere::bytes_of(p); // (a map on another disk too)
}
bool library_name(const std::string& s) { return s.rfind("feditor_", 0) == 0 && s.size() > 8 && s.find_first_of("\\/:") == std::string::npos && s.find("..") == std::string::npos; }
void remove_library(const fs::path& root, const std::string& lib) {
    if (!library_name(lib)) return;
    std::error_code ec;
    fs::remove_all(root / "Splines" / lib, ec);
    fs::remove_all(root / "Sceneryobjects" / lib, ec);
}

// The feditor_* libraries a file speaks of, ANSI or UTF-16, in small letters.
void libraries_in(const std::string& b, std::set<std::string>& out) {
    for (const bool wide : {false, true}) {
        std::string want = "feditor_";
        if (wide) {
            std::string w;
            for (const char c : want) w += c, w += '\0';
            want = w;
        }
        const std::size_t step = wide ? 2 : 1;
        for (std::size_t at = 0; (at = b.find(want, at)) != std::string::npos; at += want.size()) {
            if (at < step || (b[at - step] != '\\' && b[at - step] != '/')) continue;
            std::string n;
            for (std::size_t i = at; i + step <= b.size() && n.size() < 80; i += step) {
                const char c = b[i];
                if (c == '\\' || c == '/' || c == '\r' || c == '\n') break;
                n += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            }
            out.insert(n);
        }
    }
}
// When a library was made (a day before, to be safe): no file older than that can speak of it, and most maps are older.
fs::file_time_type made_at(const fs::path& root, const std::string& lib) {
    std::error_code ec;
    auto t = fs::file_time_type::max();
    for (const char* in : {"Splines", "Sceneryobjects"})
        for (const auto& f : fs::directory_iterator(root / in / lib, ec)) {
            std::error_code e;
            if (const auto w = f.last_write_time(e); !e) t = (std::min)(t, w);
        }
    return t == fs::file_time_type::max() ? fs::file_time_type::min() : t - std::chrono::hours(24);
}
// ... all the maps, and the ones kept to go back to. unsure: one is on a disk that is not there, and nobody knows what it uses.
std::set<std::string> libraries_in_use(const fs::path& root, std::atomic<float>* progress, const std::atomic<bool>* stop, fs::file_time_type since, std::set<std::string>* of_maps = nullptr, bool* unsure = nullptr) {
    std::vector<fs::path> files;
    std::error_code ec;
    const auto folder = [&](const fs::path& dir) {
        map::elsewhere::each_file(
            dir,
            [&](const fs::directory_entry& f) {
                std::error_code e2;
                if (const auto w = f.last_write_time(e2); !e2 && w < since) return;
                const auto x = f.path().extension();
                if (_wcsicmp(x.c_str(), L".map") == 0 || _wcsicmp(f.path().filename().c_str(), L"global.cfg") == 0 || f.path().filename() == kRecipe) files.push_back(f.path());
            },
            [&](const fs::path& lost) {
                if (unsure && map::elsewhere::is_link(lost)) *unsure = true;
            });
    };
    folder(root / "maps");
    const std::size_t in_maps = files.size();
    for (const auto& d : fs::directory_iterator(root / ".feditor", ec)) { // (edit copies, unfinished work, what a crash left)
        std::error_code e;
        const auto n = d.path().filename().wstring();
        if (d.is_directory(e) && n != L"osm" && n != L"gtfs" && n != L"restore") folder(d.path());
    }
    std::set<std::string> out;
    std::mutex mu;
    std::atomic<std::size_t> at{0};
    std::vector<std::thread> v;
    for (unsigned i = 0; i < (std::clamp)(std::thread::hardware_concurrency() / 2, 2u, 8u); ++i)
        v.emplace_back([&] {
            std::set<std::string> mine, theirs; // (theirs: of the maps themselves)
            for (std::size_t k; (k = at++) < files.size() && !(stop && *stop);) {
                libraries_in(read_bytes(files[k]), k < in_maps ? theirs : mine);
                if (progress) *progress = static_cast<float>(k + 1) / static_cast<float>(files.size());
            }
            std::lock_guard<std::mutex> lk(mu);
            out.insert(mine.begin(), mine.end());
            out.insert(theirs.begin(), theirs.end());
            if (of_maps) of_maps->insert(theirs.begin(), theirs.end());
        });
    for (auto& t : v) t.join();
    return out;
}

// Folders of updates that did not end (the program was closed or crashed): their process is gone.
std::vector<std::pair<fs::path, std::string>> unfinished_updates(const fs::path& root) {
    std::vector<std::pair<fs::path, std::string>> v;
    std::error_code ec;
    for (const auto& d : fs::directory_iterator(root / ".feditor", ec)) {
        if (d.path().filename().wstring().rfind(L"actualizar_", 0) != 0) continue;
        std::ifstream in(d.path() / kUpdateMark, std::ios::binary);
        DWORD pid = 0;
        std::string lib;
        if (!(in >> pid >> lib)) continue;
        if (pid == GetCurrentProcessId()) continue;
        if (const HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) {
            DWORD code = 0;
            const bool alive = GetExitCodeProcess(h, &code) && code == STILL_ACTIVE;
            CloseHandle(h);
            if (alive) continue;
        }
        v.push_back({d.path(), lib});
    }
    return v;
}
void remove_update(const Update& u) {
    std::error_code ec;
    if (!u.stage.empty() && fs::exists(u.stage / kUpdateMark, ec)) fs::remove_all(u.stage, ec);
    // (closed right after the maps were exchanged: the library is the one of the map in use by now)
    if (!map::elsewhere::missing(u.root).empty()) return; // (it may be of one whose disk is not there)
    for (const auto& d : fs::directory_iterator(u.root / "maps", ec)) {
        Recipe r;
        std::error_code e;
        if (fs::exists(d.path() / kRecipe, e) && read_recipe(d.path() / kRecipe, r) && _stricmp(r.lib.c_str(), u.lib.c_str()) == 0) return;
    }
    remove_library(u.root, u.lib);
}

// ---- what the user did ----

// The same thing in either version: its library's name and its own number may be others.
std::string kind_of(const fs::path& f) {
    std::string s = path_utf8(f);
    for (char& c : s) c = c == '/' ? '\\' : static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (const auto at = s.find("\\feditor_"); at != std::string::npos) {
        const auto a = s.find('\\', at + 1), b = s.rfind('\\');
        std::string name = s.substr(b + 1);
        std::erase_if(name, [](char c) { return c >= '0' && c <= '9'; });
        return a == std::string::npos ? name : s.substr(a, b >= a ? b - a + 1 : 0) + name;
    }
    return s;
}
bool same_place(const map::MapObjectInst& a, const map::MapObjectInst& b) {
    return std::fabs(a.position.x - b.position.x) < 2e-3f && std::fabs(a.position.y - b.position.y) < 2e-3f && std::fabs(a.position.z - b.position.z) < 2e-3f &&
           std::fabs(a.rotation_deg.x - b.rotation_deg.x) < 0.02f && std::fabs(a.rotation_deg.y - b.rotation_deg.y) < 0.02f && std::fabs(a.rotation_deg.z - b.rotation_deg.z) < 0.02f;
}
bool same_place(const map::SplineInst& a, const map::SplineInst& b) {
    return std::fabs(a.position.x - b.position.x) < 2e-3f && std::fabs(a.position.y - b.position.y) < 2e-3f && std::fabs(a.position.z - b.position.z) < 2e-3f &&
           std::fabs(a.heading_deg - b.heading_deg) < 0.01f && std::fabs(a.length - b.length) < 5e-3f && std::fabs(a.radius - b.radius) < 0.02f;
}

struct Carried {
    int added = 0, changed = 0, removed = 0, lost = 0, tiles_kept = 0, ground = 0;
    std::set<std::int32_t> ids; // the user's own that are in the new one
};

// Into n what `now` has that `was` (as it was generated; may be missing) had not. mine: is this number the user's?
bool carry_tile(map::MapTileData& n, const map::MapTileData& now, const map::MapTileData* was, const std::function<bool(std::int32_t)>& mine, const std::set<std::int32_t>& driven,
                Carried& c, const fs::path& root, const std::string& old_lib, const std::string& new_lib) {
    bool any = false;
    std::unordered_map<std::int32_t, std::int32_t> as; // the old one's number -> the new one's
    std::vector<char> used(n.objects.size(), 0), used_s(n.splines.size(), 0), gone(n.objects.size(), 0), gone_s(n.splines.size(), 0);
    const auto object_like = [&](const map::MapObjectInst& o) {
        const auto k = kind_of(o.sco_path);
        int best = -1;
        double gap = 1.0;
        for (std::size_t i = 0; i < n.objects.size(); ++i) {
            const auto& q = n.objects[i];
            const double d = std::hypot(q.position.x - o.position.x, q.position.y - o.position.y);
            if (used[i] || d >= gap || kind_of(q.sco_path) != k) continue;
            best = static_cast<int>(i), gap = d;
        }
        if (best >= 0) used[static_cast<std::size_t>(best)] = 1;
        return best;
    };
    const auto spline_like = [&](const map::SplineInst& s) {
        int best = -1;
        double gap = 0.6;
        for (std::size_t i = 0; i < n.splines.size(); ++i) {
            const auto& q = n.splines[i];
            const double d = std::hypot(q.position.x - s.position.x, q.position.y - s.position.y);
            if (used_s[i] || d >= gap || std::fabs(std::remainder(q.heading_deg - s.heading_deg, 360.0)) > 3 || std::fabs(q.length - s.length) > 2) continue;
            best = static_cast<int>(i), gap = d;
        }
        if (best >= 0) used_s[static_cast<std::size_t>(best)] = 1;
        return best;
    };
    // what was generated: moved, changed, taken away
    std::unordered_map<std::int32_t, const map::MapObjectInst*> now_o;
    std::unordered_map<std::int32_t, const map::SplineInst*> now_s;
    for (const auto& o : now.objects) now_o[o.id] = &o;
    for (const auto& s : now.splines) now_s[s.id] = &s;
    const std::size_t n_o = n.objects.size(), n_s = n.splines.size();
    if (was) {
        for (const auto& o : was->objects) {
            const auto it = now_o.find(o.id);
            const bool out = it == now_o.end();
            if (!out && same_place(o, *it->second) && o.sco_path == it->second->sco_path && o.strings == it->second->strings) continue;
            const int i = object_like(o);
            if (i < 0) {
                ++c.lost;
                continue;
            }
            auto& q = n.objects[static_cast<std::size_t>(i)];
            as[o.id] = q.id;
            any = true;
            if (out) {
                gone[static_cast<std::size_t>(i)] = 1, ++c.removed;
                continue;
            }
            const auto& u = *it->second;
            if (!same_place(o, u)) q.position = u.position, q.rotation_deg = u.rotation_deg;
            if (o.sco_path != u.sco_path) q.sco_path = u.sco_path;
            if (o.strings != u.strings) q.strings = u.strings, q.string_line_count = u.string_line_count;
            ++c.changed;
        }
        for (const auto& s : was->splines) {
            const auto it = now_s.find(s.id);
            const bool out = it == now_s.end();
            if (!out && same_place(s, *it->second) && s.sli_path == it->second->sli_path) continue;
            const int i = spline_like(s);
            if (i < 0 || (out && driven.count(n.splines[static_cast<std::size_t>(i)].id))) { // (a line runs over it: it stays)
                ++c.lost;
                continue;
            }
            auto& q = n.splines[static_cast<std::size_t>(i)];
            as[s.id] = q.id;
            any = true;
            if (out) {
                gone_s[static_cast<std::size_t>(i)] = 1, ++c.removed;
                continue;
            }
            const auto& u = *it->second;
            q.position = u.position, q.heading_deg = u.heading_deg, q.length = u.length, q.radius = u.radius, q.start_grad = u.start_grad, q.end_grad = u.end_grad;
            q.use_delta_height = u.use_delta_height, q.delta_height = u.delta_height, q.is_spline_h = u.is_spline_h;
            q.cant_start = u.cant_start, q.cant_end = u.cant_end, q.skew_start = u.skew_start, q.skew_end = u.skew_end;
            if (s.sli_path != u.sli_path) q.sli_path = u.sli_path;
            ++c.changed;
        }
    }
    // the user's own; what they hang on is found again by its place
    const auto same_as = [&](std::int32_t id) -> std::int32_t {
        if (id == 0 || mine(id)) return id;
        if (const auto it = as.find(id); it != as.end()) return it->second;
        std::int32_t to = 0;
        if (const auto o = now_o.find(id); o != now_o.end()) {
            if (const int i = object_like(*o->second); i >= 0 && !gone[static_cast<std::size_t>(i)]) to = n.objects[static_cast<std::size_t>(i)].id;
        } else if (const auto s = now_s.find(id); s != now_s.end()) {
            if (const int i = spline_like(*s->second); i >= 0 && !gone_s[static_cast<std::size_t>(i)]) to = n.splines[static_cast<std::size_t>(i)].id;
        }
        return as[id] = to;
    };
    const auto new_look = [&](const fs::path& f) { // (a street's file says all of its shape: the new library's, where it has it)
        const auto dir = path_utf8(f.parent_path().filename());
        if (dir != old_lib || path_utf8(f.filename()).rfind("calle_", 0) != 0) return f;
        const fs::path to = f.parent_path().parent_path() / new_lib / f.filename();
        std::error_code ec;
        return fs::exists(to.is_absolute() ? to : root / to, ec) ? to : f;
    };
    std::vector<map::SplineInst> add_s;
    std::vector<map::MapObjectInst> add_o;
    for (const auto& s : now.splines)
        if (mine(s.id)) {
            auto q = s;
            q.sli_path = new_look(q.sli_path);
            q.next_id = same_as(q.next_id), q.prev_id = same_as(q.prev_id);
            add_s.push_back(std::move(q));
        }
    for (const auto& o : now.objects)
        if (mine(o.id)) {
            auto q = o;
            q.varparent_id = same_as(q.varparent_id);
            add_o.push_back(std::move(q));
        }
    std::vector<map::MapAttachObjectInst> add_a;
    for (const auto& a : now.attachments)
        if (mine(a.child_id)) {
            auto q = a;
            q.parent_id = same_as(q.parent_id), q.varparent_id = same_as(q.varparent_id);
            if (q.parent_id == 0) ++c.lost;
            else add_a.push_back(std::move(q));
        }
    std::vector<std::pair<map::MapSplineAttachmentInst, std::int32_t>> add_sa; // with its spline
    for (const auto& a : now.spline_attachments)
        if (mine(a.instance_id)) {
            const auto i = static_cast<std::size_t>(a.spline_index);
            const auto on = a.spline_index >= 0 && i < now.splines.size() ? same_as(now.splines[i].id) : 0;
            if (on == 0) ++c.lost;
            else add_sa.push_back({a, on}), add_sa.back().first.varparent_id = same_as(a.varparent_id);
        }
    // out, and in
    if (std::any_of(gone.begin(), gone.end(), [](char g) { return g != 0; }) || std::any_of(gone_s.begin(), gone_s.end(), [](char g) { return g != 0; })) {
        std::set<std::int32_t> left;
        std::vector<int> index(n_s, -1);
        std::vector<map::SplineInst> s;
        std::vector<map::MapObjectInst> o;
        for (std::size_t i = 0; i < n_s; ++i)
            if (gone_s[i]) left.insert(n.splines[i].id);
            else index[i] = static_cast<int>(s.size()), s.push_back(std::move(n.splines[i]));
        for (std::size_t i = 0; i < n_o; ++i)
            if (gone[i]) left.insert(n.objects[i].id);
            else o.push_back(std::move(n.objects[i]));
        n.splines = std::move(s), n.objects = std::move(o);
        for (auto& q : n.splines) {
            if (left.count(q.next_id)) q.next_id = 0;
            if (left.count(q.prev_id)) q.prev_id = 0;
        }
        std::erase_if(n.attachments, [&](const auto& a) { return left.count(a.parent_id) > 0; });
        std::erase_if(n.spline_attachments, [&](auto& a) {
            if (a.spline_index < 0 || static_cast<std::size_t>(a.spline_index) >= index.size()) return false;
            a.spline_index = index[static_cast<std::size_t>(a.spline_index)];
            return a.spline_index < 0;
        });
    }
    any |= !add_s.empty() || !add_o.empty() || !add_a.empty() || !add_sa.empty();
    c.added += static_cast<int>(add_s.size() + add_o.size() + add_a.size() + add_sa.size());
    for (auto& s : add_s) c.ids.insert(s.id), n.splines.push_back(std::move(s));
    for (auto& o : add_o) c.ids.insert(o.id), n.objects.push_back(std::move(o));
    for (auto& a : add_a) c.ids.insert(a.child_id), n.attachments.push_back(std::move(a));
    for (auto& [a, on] : add_sa) {
        const auto it = std::find_if(n.splines.begin(), n.splines.end(), [on = on](const auto& s) { return s.id == on; });
        if (it == n.splines.end()) continue;
        a.spline_index = static_cast<std::int32_t>(it - n.splines.begin());
        c.ids.insert(a.instance_id);
        n.spline_attachments.push_back(std::move(a));
    }
    if (any) n.objects_from_file_order.clear();
    return any;
}

std::string cfg_text_of(const std::string& b) { // (as plain characters)
    std::string t = b;
    std::erase(t, '\0');
    return t;
}
// the names of the traffic's and the depots' groups
std::vector<std::string> ai_groups(const fs::path& f) {
    std::vector<std::string> v;
    std::istringstream in(cfg_text_of(read_bytes(f)));
    for (std::string l; std::getline(in, l);) {
        if (l.rfind("[aigroup", 0) != 0 || !std::getline(in, l)) continue;
        while (!l.empty() && (l.back() == '\r' || l.back() == ' ')) l.pop_back();
        v.push_back(l);
    }
    return v;
}

// Everything the old map has that the new one has not, into the new one's folder.
std::string carry_over(Update& u, Carried& c) {
    std::error_code ec;
    auto from = map::load_global_map(u.live / "global.cfg"), to = map::load_global_map(u.made / "global.cfg");
    if (!from || !to || to->tiles.empty()) return tr_lit("No se pudo leer el global.cfg del mapa");
    Recipe old;
    (void)read_recipe(u.live / kRecipe, old);
    std::set<TileKey> made;
    for (const auto& t : to->tiles) made.insert({t.grid_x, t.grid_y});
    // numbers over the ceiling that an enlargement gave its streets, not the user
    std::int32_t ext_lo = 0, ext_hi = 0;
    for (const auto& e : old.edges)
        for (const auto& p : e.pieces)
            if (p.id >= Gen::id_ceiling) {
                if (ext_lo == 0 || p.id < ext_lo) ext_lo = p.id;
                ext_hi = (std::max)(ext_hi, p.id);
            }
    std::set<std::int32_t> driven; // the splines the lines run over
    for (const auto& f : fs::directory_iterator(u.made / "TTData", ec)) {
        if (f.path().extension() != ".ttr") continue;
        std::istringstream in(cfg_text_of(read_bytes(f.path())));
        for (std::string l; std::getline(in, l);)
            if (l.rfind("[track_entry]", 0) == 0 && std::getline(in, l)) driven.insert(std::atoi(l.c_str()));
    }
    std::set<std::int32_t> kept_ids; // what is on the tiles taken over whole
    std::string more_tiles;
    for (const auto& ref : from->tiles) {
        const TileKey k{ref.grid_x, ref.grid_y};
        const auto file = ref.tile_path.filename();
        const auto n_file = u.made / file;
        if (!made.count(k)) { // enlarged by hand, a zone, or the user's own: as it is
            for (const wchar_t* sx : {L"", L".terrain", L".LM.bmp", L".water"}) {
                const fs::path a = ref.tile_path.wstring() + sx, b = n_file.wstring() + sx;
                if (fs::exists(a, ec) && !fs::copy_file(a, b, fs::copy_options::overwrite_existing, ec)) return std::string(tr_lit("No se pudo escribir ")) + path_utf8(b.filename());
            }
            more_tiles += "\r\n[map]\r\n" + std::to_string(k.first) + "\r\n" + std::to_string(k.second) + "\r\n" + path_utf8(file) + "\r\n";
            ++c.tiles_kept;
            map::invalidate_map_tile_cache(ref.tile_path);
            if (const auto t = map::load_map_tile(ref.tile_path, u.root)) {
                for (const auto& s : t->splines) kept_ids.insert(s.id);
                for (const auto& o : t->objects) kept_ids.insert(o.id);
            }
            continue;
        }
        map::invalidate_map_tile_cache(ref.tile_path);
        map::invalidate_map_tile_cache(n_file);
        const auto now = map::load_map_tile(ref.tile_path, u.root);
        auto fresh = map::load_map_tile(n_file, u.root);
        if (!fresh) return std::string(tr_lit("No se pudo leer ")) + path_utf8(file);
        // (as it was generated, under its own name: before the user first saved it)
        const auto base_of = [&](const wchar_t* sx) {
            const fs::path rel = file.wstring() + sx, to_ = u.stage / "antes" / rel;
            const auto f = map::restore_baseline_file(u.live, rel);
            if (f.empty()) return fs::path{};
            fs::create_directories(to_.parent_path(), ec);
            return fs::copy_file(f, to_, fs::copy_options::overwrite_existing, ec) ? to_ : fs::path{};
        };
        const auto was_file = base_of(L"");
        std::optional<map::MapTileData> was;
        if (!was_file.empty()) was = map::load_map_tile(was_file, u.root);
        const auto keep_pure = [&](const fs::path& f) { // (as generated: the next update tells by it what was changed)
            fs::create_directories(u.stage / "puro", ec);
            fs::copy_file(f, u.stage / "puro" / f.filename(), fs::copy_options::overwrite_existing, ec);
        };
        const bool grown = ext_hi > 0 && now && std::any_of(now->splines.begin(), now->splines.end(), [&](const auto& s) { return s.id >= ext_lo && s.id <= ext_hi; });
        const auto mine = [&](std::int32_t id) { return id >= Gen::id_ceiling && !(grown && id >= ext_lo - 1000 && id <= ext_hi + 20000); };
        if (now && carry_tile(*fresh, *now, was ? &*was : nullptr, mine, driven, c, u.root, u.old_lib, u.lib)) {
            keep_pure(n_file);
            if (!map::write_tile_map_file(n_file, *fresh, u.root)) return std::string(tr_lit("No se pudo escribir ")) + path_utf8(file);
            map::invalidate_map_tile_cache(n_file);
        }
        // the ground: what was raised or dug, over the new one
        const fs::path rel_t = file.wstring() + L".terrain";
        if (const auto tb = base_of(L".terrain"); !tb.empty()) {
            const auto read = [](const fs::path& tile) { return editor::load_terrain_heights(tile).value_or(std::vector<float>{}); };
            const auto a = read(u.stage / "antes" / file), b = read(ref.tile_path);
            auto h = read(n_file);
            bool diff = false;
            if (a.size() == b.size() && a.size() == h.size())
                for (std::size_t i = 0; i < h.size(); ++i)
                    if (std::fabs(b[i] - a[i]) > 1e-3f) h[i] += b[i] - a[i], diff = true;
            if (diff) {
                keep_pure(u.made / rel_t);
                (void)map::write_terrain_heights(n_file, h);
                (void)map::write_tile_lightmap_bmp(n_file, h);
                ++c.ground;
            }
        }
        const fs::path rel_w = file.wstring() + L".water";
        if (const auto wb = base_of(L".water"); !wb.empty() && fs::exists(u.live / rel_w, ec) && read_bytes(wb) != read_bytes(u.live / rel_w)) {
            keep_pure(u.made / rel_w);
            fs::copy_file(u.live / rel_w, u.made / rel_w, fs::copy_options::overwrite_existing, ec);
        }
    }
    // other files: the user's own pictures, holidays, announcements ... not what is made with the map
    for (fs::recursive_directory_iterator it(u.live, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code e;
        if (!it->is_regular_file(e)) continue;
        const auto rel = it->path().lexically_relative(u.live);
        const auto name = rel.filename().wstring();
        if (rel.begin()->wstring() == L"TTData" || name.rfind(L"tile_", 0) == 0 || name.find(L".antes_de_ampliar") != std::wstring::npos || name.find(L".f4new") != std::wstring::npos ||
            rel.extension() == ".hof" || rel.extension() == ".bak" || fs::exists(u.made / rel, e))
            continue;
        fs::create_directories((u.made / rel).parent_path(), e);
        fs::copy_file(it->path(), u.made / rel, e);
    }
    // the buses and cars chosen since
    if (const auto a = ai_groups(u.live / "ailists.cfg"); !a.empty() && a == ai_groups(u.made / "ailists.cfg"))
        fs::copy_file(u.live / "ailists.cfg", u.made / "ailists.cfg", fs::copy_options::overwrite_existing, ec);
    // global.cfg: the tiles taken over, the next number, the user's entry points
    {
        std::string b = read_bytes(u.made / "global.cfg");
        const bool u16 = b.size() > 1 && b[0] == '\xFF' && b[1] == '\xFE';
        const auto wide = [&](const std::string& s) {
            std::string w;
            for (const char ch : s) {
                w += ch;
                if (u16) w += '\0';
            }
            return w;
        };
        const auto next_of = [](const std::string& raw) {
            const auto t = cfg_text_of(raw);
            const auto at = t.find("[NextIDCode]");
            const auto p = at == std::string::npos ? at : t.find('\n', at);
            return p == std::string::npos ? 0 : std::atoi(t.c_str() + p + 1);
        };
        std::int32_t next = (std::max)(next_of(b), next_of(read_bytes(u.live / "global.cfg")));
        if (!c.ids.empty()) next = (std::max)(next, *c.ids.rbegin() + 1);
        if (!kept_ids.empty()) next = (std::max)(next, *kept_ids.rbegin() + 1);
        if (auto at = b.find(wide("[NextIDCode]")); at != std::string::npos) {
            const auto nl = wide("\n");
            if ((at = b.find(nl, at)) != std::string::npos) {
                at += nl.size();
                std::size_t e = at;
                const std::size_t w = u16 ? 2 : 1;
                while (e + w <= b.size() && b[e] >= '0' && b[e] <= '9') e += w;
                b.replace(at, e - at, wide(std::to_string(next)));
            }
        }
        b += wide(more_tiles);
        if (!replace_file(u.made / "global.cfg", b)) return std::string(tr_lit("No se pudo escribir ")) + "global.cfg";
        auto g = map::load_global_map(u.made / "global.cfg");
        if (!g) return tr_lit("No se pudo leer el global.cfg del mapa");
        auto eps = g->entrypoints;
        for (auto ep : from->entrypoints) {
            if (!c.ids.count(ep.id) && !kept_ids.count(ep.id)) continue;
            if (ep.category < 0 || static_cast<std::size_t>(ep.category) >= from->tiles.size()) continue;
            const auto& t = from->tiles[static_cast<std::size_t>(ep.category)];
            ep.category = map::get_kachel_index_with_coord(*g, t.grid_x, t.grid_y);
            ep.type = static_cast<std::int32_t>(eps.size());
            if (ep.category >= 0) eps.push_back(ep);
        }
        if (eps.size() != g->entrypoints.size()) (void)map::save_global_entrypoints(u.made / "global.cfg", eps);
    }
    // the streets of the tiles taken over, for when the map is enlarged there
    if (Recipe now; !kept_ids.empty() && !old.edges.empty() && read_recipe(u.made / kRecipe, now) && std::fabs(now.lat - old.lat) < 1e-7 && std::fabs(now.lon - old.lon) < 1e-7) {
        std::vector<Edge> es;
        std::set<int> at;
        for (auto e : old.edges) {
            std::erase_if(e.pieces, [&](const Piece& p) { return !kept_ids.count(p.id); });
            if (!e.pieces.empty()) at.insert(e.a), at.insert(e.b), es.push_back(std::move(e));
        }
        Frame fr;
        fr.set_origin(old.lat, old.lon);
        std::ostringstream o;
        o.imbue(std::locale::classic());
        o.precision(12);
        const int first = static_cast<int>(now.clusters.size());
        for (std::size_t i = 0; i < old.clusters.size(); ++i) {
            TileKey k;
            fr.tile_of(old.clusters[i].c, k.first, k.second);
            put_cluster(o, old.clusters[i], old.made[i] && !made.count(k));
        }
        for (const auto& e : es) put_edge(o, e, first);
        std::string t = now.text;
        if (!t.empty() && t.back() != '\n') t += '\n';
        (void)replace_file(u.made / kRecipe, t + o.str());
    }
    return {};
}

bool move_folder(const fs::path& a, const fs::path& b) {
    for (int i = 0; i < 20; ++i) { // (an indexer or a virus scanner may have a file for a moment)
        if (MoveFileExW(a.c_str(), b.c_str(), 0)) return true;
        Sleep(100);
    }
    return false;
}

std::string info_of(const fs::path& dir, const char* what) {
    std::ifstream in(dir / "info.txt", std::ios::binary);
    for (std::string l; std::getline(in, l);)
        if (l.rfind(std::string(what) + "=", 0) == 0) return l.substr(std::strlen(what) + 1);
    return {};
}
void write_info(const fs::path& dir, const std::string& lib) {
    const std::time_t t = std::time(nullptr);
    std::tm l{};
    localtime_s(&l, &t);
    char b[40]{};
    std::strftime(b, sizeof(b), "%Y-%m-%d %H:%M", &l);
    std::ofstream(dir / "info.txt", std::ios::binary | std::ios::trunc) << "Feditor\ntime=" << b << "\nlib=" << lib << "\n";
}
// What Feditor keeps of a map beside it (its restore points, what a crash left) goes with the version it is of.
constexpr const char* kBeside[] = {"restore", "recovered"};

std::string swap_folders(const Update& u) {
    std::error_code ec;
    const auto data = map::feditor_data_dir(u.root), prev = previous_dir(u.live);
    // the one before the last: no more needed
    const std::string stale = info_of(prev, "lib");
    if (fs::exists(prev, ec)) {
        for (const auto& l : map::elsewhere::remove_tree(u.root, prev, ec)) log::warn("routegen: the version before stays in " + path_utf8(l));
        if (fs::exists(prev / "mapa", ec)) return tr_lit("No se pudo borrar la versión anterior del mapa: cerrá lo que la esté usando");
    }
    fs::create_directories(prev, ec);
    if (!move_folder(u.live, prev / "mapa")) {
        fs::remove_all(prev, ec);
        return tr_lit("No se pudo cambiar el mapa: cerrá OMSI o la carpeta del mapa y probá de nuevo");
    }
    if (!move_folder(u.made, u.live)) {
        (void)move_folder(prev / "mapa", u.live);
        return tr_lit("No se pudo cambiar el mapa: cerrá OMSI o la carpeta del mapa y probá de nuevo");
    }
    for (const char* n : kBeside)
        if (const auto d = data / n / u.live.filename(); fs::exists(d, ec)) (void)move_folder(d, prev / n);
    write_info(prev, u.old_lib);
    for (const auto& f : fs::directory_iterator(u.stage / "puro", ec)) (void)map::restore_put_baseline(u.live, f.path().filename(), f.path());
    if (library_name(stale) && _stricmp(stale.c_str(), u.old_lib.c_str()) != 0 && _stricmp(stale.c_str(), u.lib.c_str()) != 0) {
        std::string low = stale;
        for (char& ch : low) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        bool unsure = false;
        const auto used = libraries_in_use(u.root, nullptr, nullptr, made_at(u.root, stale), nullptr, &unsure);
        if (!unsure && !used.count(low)) remove_library(u.root, stale);
    }
    return {};
}

bool put_now(Job& job, Update u) {
    Carried c;
    const auto t0 = std::chrono::steady_clock::now();
    std::string why;
    try {
        why = carry_over(u, c);
        if (why.empty()) why = swap_folders(u);
    } catch (const std::exception& e) {
        why = e.what();
    }
    if (!why.empty()) {
        log::warn("routegen: update: " + why);
        remove_update(u);
        job.edit([&](Snapshot& s) { s.failed = true, s.error = why; });
        return false;
    }
    std::error_code ec;
    fs::remove_all(u.stage, ec);
    // one that was on another disk goes back there (the version before is a link by now, to the folder it was in)
    if (const auto was = map::elsewhere::target_of(previous_dir(u.live) / "mapa")) {
        job.set(tr_lit("Llevando el mapa a su disco"));
        map::elsewhere::Progress p;
        if (const auto no = map::elsewhere::move_out(u.root, u.live, was->parent_path(), p); !no.empty()) {
            log::warn("routegen: update: the map stays on OMSI's disk: " + no);
            job.note(std::string(tr_lit("El mapa nuevo quedó en el disco de OMSI:")) + " " + no);
        }
    }
    map::invalidate_map_tile_cache({});
    (void)tt::write_map_hof(u.live, u.live / (u.live.filename().wstring() + L".hof"));
    char b[300];
    if (c.added + c.changed + c.removed + c.ground + c.tiles_kept) {
        std::snprintf(b, sizeof(b), tr_lit("De tus cambios quedaron: %d objetos o calles agregados, %d movidos, %d borrados, %d terrenos, %d tiles tuyos"), c.added, c.changed, c.removed, c.ground,
                      c.tiles_kept);
        job.note(b);
    }
    if (c.lost) {
        std::snprintf(b, sizeof(b), tr_lit("%d cambios tuyos no encontraron su lugar en el mapa nuevo: están en la versión anterior"), c.lost);
        job.note(b);
    }
    log::info("routegen: update: put in " + std::to_string(std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count()) + " s: " + std::to_string(c.added) + " added, " +
              std::to_string(c.changed) + " changed, " + std::to_string(c.removed) + " removed, " + std::to_string(c.lost) + " lost, " + std::to_string(c.ground) + " grounds, " +
              std::to_string(c.tiles_kept) + " tiles kept");
    job.set(tr_lit("Listo"));
    job.edit([&](Snapshot& s) { s.global_cfg = u.live / "global.cfg", s.openable = true, s.done = true; });
    return true;
}

} // namespace

std::string update_problem(const fs::path& map_dir) {
    std::error_code ec;
    if (map_dir.empty() || !fs::exists(map_dir / "global.cfg", ec)) return tr_lit("No hay un mapa abierto");
    if (!fs::exists(map_dir / kRecipe, ec)) return tr_lit("Este mapa no se puede actualizar: no salió de una línea de colectivo o es de una versión vieja.");
    if (map::workspace_open_elsewhere(map_dir)) return tr_lit("El mapa está abierto en otra ventana de Feditor: cerrala primero.");
    if (map::pending_recovered_edits(map_dir)) return tr_lit("Este mapa tiene cambios recuperados sin revisar: abrilo y decidí qué hacer con ellos primero.");
    return {};
}

bool made_with(const fs::path& map_dir, Options& out) {
    Recipe r;
    if (!read_recipe(map_dir / kRecipe, r)) return false;
    out = r.whole;
    out.omsi_root = map_dir.parent_path().parent_path();
    out.folder = path_utf8(map_dir.filename());
    if (const auto g = map::load_global_map(map_dir / "global.cfg")) out.friendly = g->friendly_name;
    return !out.lines.empty();
}

bool start_update(Job& job, Options opt) {
    struct KeyWiper {
        std::string& value;
        ~KeyWiper() { clear_hk_api_key(value); }
    } key_wiper{opt.hk_3d_api_key};
    if (job.running()) return false;
    {
        std::lock_guard<std::mutex> lk(g_upd_mu);
        if (g_upd_made) return false;
        g_upd = opt;
    }
    if (job.start(opt)) return true;
    std::lock_guard<std::mutex> lk(g_upd_mu);
    g_upd.reset();
    return false;
}
bool last_was_update() { return g_upd_last; }

void set_edited_map(const fs::path& live) {
    std::lock_guard<std::mutex> lk(g_upd_mu);
    if (g_upd_open != live) g_upd_open = live;
}
bool update_waiting(const fs::path& live) {
    std::lock_guard<std::mutex> lk(g_upd_mu);
    std::error_code ec;
    return g_upd_made && !live.empty() && fs::equivalent(g_upd_made->live, live, ec);
}
bool update_pending() {
    std::lock_guard<std::mutex> lk(g_upd_mu);
    return g_upd_made.has_value();
}
bool put_update(Job& job) {
    std::optional<Update> u;
    {
        std::lock_guard<std::mutex> lk(g_upd_mu);
        u.swap(g_upd_made);
    }
    return u && put_now(job, std::move(*u));
}
void drop_update() {
    std::optional<Update> u;
    {
        std::lock_guard<std::mutex> lk(g_upd_mu);
        u.swap(g_upd_made);
    }
    if (u) remove_update(*u);
}

// True: there was one to run.
static bool run_update(Job& job) {
    std::optional<Options> opt;
    {
        std::lock_guard<std::mutex> lk(g_upd_mu);
        opt.swap(g_upd);
    }
    struct KeyWiper {
        std::optional<Options>& value;
        ~KeyWiper() {
            if (value) clear_hk_api_key(value->hk_3d_api_key);
        }
    } key_wiper{opt};
    g_upd_last = opt.has_value();
    if (!opt) return false;
    const auto fail = [&](const std::string& e) {
        job.edit([&](Snapshot& s) { s.failed = true, s.error = e; });
        return true;
    };
    Update u;
    u.root = opt->omsi_root;
    u.live = u.root / "maps" / fs::u8path(opt->folder);
    undo_cut_extensions(u.root);
    (void)map::stash_crashed_workspace(u.live);
    if (const auto why = update_problem(u.live); !why.empty()) return fail(why);
    Recipe old;
    if (!read_recipe(u.live / kRecipe, old)) return fail(tr_lit("La receta del mapa está dañada: no se puede actualizar"));
    u.old_lib = old.lib;
    const auto pending = note_pending(job, u.root, "actualizar", opt->folder, &*opt, {});
    for (const auto& [dir, lib] : unfinished_updates(u.root)) remove_update({u.root, {}, dir, {}, lib, {}});
    std::error_code ec;
    // a library's name that nothing has
    const std::string base = "feditor_" + folder_stem(opt->folder, opt->omsi_root);
    for (int n = 1;; ++n) {
        u.lib = n == 1 ? base : base + "_" + std::to_string(n);
        if (!fs::exists(u.root / "Splines" / u.lib, ec) && !fs::exists(u.root / "Sceneryobjects" / u.lib, ec)) break;
    }
    u.stage = map::feditor_data_dir(u.root) / (kUpdateDir + std::to_string(GetCurrentProcessId()));
    fs::remove_all(u.stage, ec);
    fs::create_directories(u.stage, ec);
    if (!write_bytes(u.stage / kUpdateMark, std::to_string(GetCurrentProcessId()) + " " + u.lib + "\n")) return fail(tr_lit("No se pudo crear la carpeta de trabajo"));
    // numbers the old one does not use: some of its tiles may stay
    if (const auto g = map::load_global_map(u.live / "global.cfg")) {
        if (opt->friendly.empty()) opt->friendly = g->friendly_name;
        std::int32_t lo = Gen::id_ceiling, hi = 0;
        std::vector<std::int32_t> ids;
        for (const auto& t : g->tiles) {
            const auto d = map::load_map_tile(t.tile_path, u.root);
            if (!d) continue;
            for (const auto& s : d->splines)
                if (s.id < Gen::id_ceiling) lo = (std::min)(lo, s.id), hi = (std::max)(hi, s.id);
            for (const auto& o : d->objects)
                if (o.id < Gen::id_ceiling) lo = (std::min)(lo, o.id), hi = (std::max)(hi, o.id);
        }
        if (hi > 0) u.first = lo > (hi - lo) * 2 + 1000 ? 1 : hi + 1;
        if (u.first > Gen::id_ceiling / 2) u.first = 1;
    }
    bool ok = false;
    {
        Gen g(*opt, job);
        clear_hk_api_key(opt->hk_3d_api_key);
        g.aside_root = u.stage;
        g.aside_lib = u.lib;
        g.next_id = u.first;
        ok = g.run();
        u.next = g.next_id;
        u.made = g.map_dir;
    }
    if (!ok || job.cancelled()) {
        remove_update(u);
        return true;
    }
    bool open = false;
    {
        std::lock_guard<std::mutex> lk(g_upd_mu);
        open = !g_upd_open.empty() && fs::equivalent(g_upd_open, u.live, ec);
        if (open) g_upd_made = u;
    }
    if (open) {
        job.set(tr_lit("Guardando y cambiando el mapa abierto"));
        return true;
    }
    job.set(tr_lit("Pasando tus cambios al mapa nuevo"));
    if (const auto why = update_problem(u.live); !why.empty()) { // (opened elsewhere meanwhile)
        remove_update(u);
        return fail(why);
    }
    (void)put_now(job, std::move(u));
    return true;
}

std::optional<PreviousMap> previous_map(const fs::path& live) {
    if (live.empty()) return {};
    const auto dir = previous_dir(live);
    std::error_code ec;
    if (!fs::exists(dir / "mapa" / "global.cfg", ec)) return {};
    PreviousMap p;
    p.dir = dir;
    p.when = info_of(dir, "time");
    p.bytes = bytes_in(dir);
    if (const auto lib = info_of(dir, "lib"); library_name(lib)) {
        const auto root = live.parent_path().parent_path();
        p.bytes += bytes_in(root / "Splines" / lib) + bytes_in(root / "Sceneryobjects" / lib);
    }
    return p;
}

std::string swap_previous_map(const fs::path& live) {
    const auto prev = previous_dir(live), data = prev.parent_path().parent_path(), aside = prev / "cambio";
    std::error_code ec;
    if (!fs::exists(prev / "mapa" / "global.cfg", ec)) return tr_lit("No hay una versión anterior guardada");
    Recipe now;
    (void)read_recipe(live / kRecipe, now);
    const char* busy = tr_lit("No se pudo cambiar el mapa: cerrá OMSI o la carpeta del mapa y probá de nuevo");
    fs::remove_all(aside, ec);
    if (!move_folder(live, aside)) return busy;
    if (!move_folder(prev / "mapa", live)) {
        (void)move_folder(aside, live);
        return busy;
    }
    (void)move_folder(aside, prev / "mapa");
    for (const char* n : kBeside) {
        const auto a = data / n / live.filename(), b = prev / n, t = prev / (std::string(n) + "_cambio");
        if (fs::exists(a, ec)) (void)move_folder(a, t);
        fs::create_directories(a.parent_path(), ec);
        if (fs::exists(b, ec)) (void)move_folder(b, a);
        if (fs::exists(t, ec)) (void)move_folder(t, b);
    }
    write_info(prev, now.lib);
    map::invalidate_map_tile_cache({});
    log::info("routegen: " + path_utf8(live.filename()) + ": the version before");
    return {};
}

std::vector<Leftover> find_leftovers(const fs::path& root, std::atomic<float>& progress, const std::atomic<bool>& stop) {
    std::vector<Leftover> v;
    std::error_code ec;
    const auto data = root / ".feditor";
    std::set<std::string> waiting; // libraries of what goes with something else
    const auto low = [](std::string s) {
        for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return s;
    };
    for (const auto& [dir, lib] : unfinished_updates(root)) {
        Leftover l;
        l.kind = Leftover::unfinished;
        l.name = path_utf8(dir.filename());
        l.paths = {dir};
        if (library_name(lib)) l.paths.push_back(root / "Splines" / lib), l.paths.push_back(root / "Sceneryobjects" / lib), waiting.insert(low(lib));
        v.push_back(std::move(l));
    }
    for (const auto& d : fs::directory_iterator(data / "cortado", ec)) { // (maps half made, put aside when they were gone on with)
        Leftover l;
        l.kind = Leftover::unfinished;
        l.name = path_utf8(d.path().filename());
        l.paths = {d.path()};
        v.push_back(std::move(l));
    }
    for (const auto& d : fs::directory_iterator(data / "mudanza", ec)) { // (moved to another disk, and the PC went off before the original was deleted)
        std::error_code e;
        if (!fs::exists(root / "maps" / d.path().filename() / "global.cfg", e)) continue;
        Leftover l;
        l.kind = Leftover::unfinished;
        l.name = path_utf8(d.path().filename());
        l.paths = {d.path()};
        v.push_back(std::move(l));
    }
    std::set<std::string> of_maps;
    auto since = fs::file_time_type::max();
    for (const auto& d : fs::directory_iterator(root / "Splines", ec))
        if (library_name(low(path_utf8(d.path().filename())))) since = (std::min)(since, made_at(root, path_utf8(d.path().filename())));
    bool unsure = false;
    const auto used = libraries_in_use(root, &progress, &stop, since, &of_maps, &unsure);
    if (stop) return {};
    std::map<std::string, Leftover> libs;
    for (const char* in : {"Splines", "Sceneryobjects"})
        for (const auto& d : fs::directory_iterator(root / in, ec)) {
            std::error_code e;
            const auto n = path_utf8(d.path().filename());
            const auto k = low(n);
            if (!d.is_directory(e) || !library_name(k) || unsure || used.count(k) || waiting.count(k)) continue;
            // (as the generator makes them: nothing else that has such a name)
            if (!fs::exists(root / "Splines" / fs::u8path(n) / "texture", e) || !fs::exists(root / "Sceneryobjects" / fs::u8path(n), e)) continue;
            auto& l = libs[k];
            l.kind = Leftover::library;
            l.name = n;
            l.paths.push_back(d.path());
        }
    for (auto& [k, l] : libs) v.push_back(std::move(l));
    for (const auto& d : fs::directory_iterator(data / "anterior", ec)) {
        Leftover l;
        l.kind = Leftover::previous;
        l.name = path_utf8(d.path().filename());
        l.paths = {d.path()};
        if (const auto lib = info_of(d.path(), "lib"); library_name(lib)) {
            // (its library goes too, unless the map itself or another one uses it)
            if (!unsure && !of_maps.count(low(lib))) l.paths.push_back(root / "Splines" / lib), l.paths.push_back(root / "Sceneryobjects" / lib);
        }
        v.push_back(std::move(l));
    }
    for (const auto& d : fs::directory_iterator(data / "restore", ec)) {
        std::error_code e;
        if (fs::exists(root / "maps" / d.path().filename() / "global.cfg", e) || map::elsewhere::is_link(root / "maps" / d.path().filename())) continue; // (or its disk is not there)
        Leftover l;
        l.kind = Leftover::restore;
        l.name = path_utf8(d.path().filename());
        l.paths = {d.path()};
        v.push_back(std::move(l));
    }
    for (const auto& d : fs::directory_iterator(data / "legacy", ec)) { // (editor_map_workspace: moved out of maps by 1.x)
        Leftover l;
        l.kind = Leftover::old_copy;
        l.name = path_utf8(d.path().filename());
        l.paths = {d.path()};
        v.push_back(std::move(l));
    }
    const std::pair<const char*, std::vector<fs::path>> kept[] = {{"aerial", {data / "osm" / "aerial"}}, {"dem", {data / "osm" / "dem", data / "osm" / "copas"}}, {"gtfs", {data / "gtfs"}}, {"regiones", {data / "osm" / "regiones"}}};
    for (const auto& [n, p] : kept) {
        Leftover l;
        l.kind = Leftover::download;
        l.name = n;
        l.paths = p;
        v.push_back(std::move(l));
    }
    for (auto& l : v)
        for (const auto& p : l.paths)
            if (!stop) l.bytes += bytes_in(p);
    std::erase_if(v, [](const Leftover& l) { return l.bytes == 0; });
    if (stop) return {};
    return v;
}

std::uintmax_t delete_leftover(const fs::path& root, const Leftover& l) {
    std::uintmax_t freed = 0;
    for (const auto& p : l.paths) {
        const auto rel = p.lexically_normal().lexically_relative(root.lexically_normal());
        std::vector<fs::path> part(rel.begin(), rel.end());
        const auto is = [&](std::size_t i, const wchar_t* n) { return i < part.size() && _wcsicmp(part[i].c_str(), n) == 0; };
        const bool lib = part.size() == 2 && (is(0, L"Splines") || is(0, L"Sceneryobjects")) && library_name(path_utf8(part[1]));
        const bool own = part.size() >= 2 && is(0, L".feditor") && part[1] != ".." && !(part.size() == 2 && !is(1, L"gtfs") && part[1].wstring().rfind(L"actualizar_", 0) != 0);
        if (!lib && !own) continue;
        const auto n = bytes_in(p);
        std::error_code ec;
        for (const auto& left : map::elsewhere::remove_tree(root, p, ec)) log::info("disk: only its link goes, it is not Feditor's or its disk is not there: " + path_utf8(left));
        freed += n - (std::min)(n, bytes_in(p));
    }
    log::info("disk: deleted " + l.name + ", " + std::to_string(freed / 1048576) + " MB");
    return freed;
}
