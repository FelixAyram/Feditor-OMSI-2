// Part of route_map_gen.cpp: what was being made when the program was closed (resume.hpp).

namespace {

std::mutex g_cut_mu;
fs::path g_cut_file;              // what is taken up again: its file goes once the new one is there
std::atomic<bool> g_cut_make{false};

// A process by its number and when it began: after the computer was off the number may be another one's.
unsigned long long began(HANDLE h) {
    FILETIME a{}, b{}, c{}, d{};
    if (!GetProcessTimes(h, &a, &b, &c, &d)) return 0;
    return (static_cast<unsigned long long>(a.dwHighDateTime) << 32) | a.dwLowDateTime;
}
std::string this_process() { return "proceso " + std::to_string(GetCurrentProcessId()) + ' ' + std::to_string(began(GetCurrentProcess())) + '\n'; }
bool still_at_it(DWORD pid, unsigned long long since) {
    if (pid == GetCurrentProcessId() && since == began(GetCurrentProcess())) return global_job().running();
    const HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h) return false;
    DWORD code = 0;
    const bool alive = GetExitCodeProcess(h, &code) && code == STILL_ACTIVE && began(h) == since;
    CloseHandle(h);
    return alive;
}
bool plain_name(const std::string& s) { return !s.empty() && s.find_first_of("\\/:") == std::string::npos && s != "." && s != ".."; }
bool inside(const fs::path& p) { // (a path written down by the generator: never out of its folder)
    if (p.empty() || p.is_absolute() || p.has_root_name()) return false;
    return std::none_of(p.begin(), p.end(), [](const fs::path& q) { return q == L".."; });
}

// What is being made, on the disk while it is.
struct Pending {
    Job& job;
    fs::path file;
    bool keep_failed = false; // (the net was down: it may be gone on with)
    Pending(Job& j, const fs::path& root, const char* what, const std::string& folder, const Options* opt, const std::vector<std::pair<std::int32_t, std::int32_t>>& tiles) : job(j) {
        std::ostringstream o;
        o.imbue(std::locale::classic());
        o.precision(12);
        o << "feditor_recorrido 1\n" << this_process() << "trabajo " << what << "\ncarpeta " << one_line(folder) << '\n';
        for (const auto& [x, y] : tiles) o << "tile " << x << ' ' << y << '\n';
        if (opt) {
            o << "nombre " << one_line(opt->friendly) << '\n';
            o << "otras " << opt->world_ground << ' ' << opt->bins << '\n';
            if (!opt->vehicle_pack.empty()) o << "vehiculos " << path_utf8(opt->vehicle_pack) << '\n';
            put_options(o, *opt, (std::max)(opt->world_ground, 0));
            write_edits(o, opt->edits);
        }
        std::error_code ec;
        const auto dir = map::feditor_data_dir(root);
        fs::create_directories(dir, ec);
        file = dir / ("retomar_" + std::to_string(GetCurrentProcessId()) + "_" + std::to_string(GetTickCount64()) + ".txt");
        const bool there = replace_file(file, o.str());
        std::lock_guard<std::mutex> lk(g_cut_mu);
        if (there && !g_cut_file.empty()) fs::remove(g_cut_file, ec);
        g_cut_file.clear();
    }
    ~Pending() {
        if (job.closing() || std::uncaught_exceptions() > 0 || (keep_failed && job.snapshot().failed)) return;
        std::error_code ec;
        fs::remove(file, ec);
    }
    Pending(const Pending&) = delete;
    Pending& operator=(const Pending&) = delete;
};

struct CutFile {
    CutJob job;
    Options opt;
    DWORD pid = 0;
    unsigned long long since = 0;
};
bool read_cut(const fs::path& f, CutFile& c) {
    Recipe r;
    (void)read_recipe(f, r); // (false: there are no streets in it; what it was made with is read all the same)
    if (r.text.rfind("feditor_recorrido 1", 0) != 0) return false;
    c.opt = r.whole;
    c.job.file = f;
    bool what = false;
    std::istringstream all(r.text);
    for (std::string line; std::getline(all, line);) {
        std::istringstream s(line);
        s.imbue(std::locale::classic());
        std::string k;
        s >> k;
        if (k == "proceso") s >> c.pid >> c.since;
        else if (k == "trabajo") {
            std::string w;
            s >> w;
            what = w == "hacer" || w == "actualizar" || w == "ampliar";
            c.job.kind = w == "ampliar" ? CutJob::extend : w == "actualizar" ? CutJob::update : CutJob::make;
        } else if (k == "carpeta") c.job.folder = line_rest(line);
        else if (k == "nombre") c.job.friendly = line_rest(line);
        else if (k == "tile") {
            std::int32_t x = 0, y = 0;
            if (s >> x >> y) c.job.tiles.push_back({x, y});
        } else if (k == "otras") {
            int world = -1, bins = 1;
            if (s >> world >> bins) c.opt.world_ground = (std::clamp)(world, -1, 1), c.opt.bins = bins != 0;
        } else if (k == "vehiculos") c.opt.vehicle_pack = fs::u8path(line_rest(line));
    }
    c.opt.folder = c.job.folder;
    c.opt.friendly = c.job.friendly;
    return what && c.pid && plain_name(c.job.folder) && (c.job.kind == CutJob::extend ? !c.job.tiles.empty() : !c.opt.lines.empty());
}

// An update was cut between its two moves: the map is in neither place but the one before's.
void bring_back(const fs::path& live) {
    std::error_code ec;
    const auto prev = previous_dir(live);
    if (fs::exists(live, ec) || !fs::exists(prev / "mapa" / "global.cfg", ec)) return;
    if (!move_folder(prev / "mapa", live)) return;
    const auto data = map::feditor_data_dir(live.parent_path().parent_path());
    for (const char* n : kBeside)
        if (fs::exists(prev / n, ec) && !fs::exists(data / n / live.filename(), ec)) (void)move_folder(prev / n, data / n / live.filename());
    log::warn("routegen: " + path_utf8(live.filename()) + ": its update was cut while it was put in its place: the map is back");
}

// The half made map out of the way, whole: somebody may have worked in it. "" it could not be moved.
fs::path put_half_aside(const fs::path& root, const fs::path& live) {
    std::error_code ec;
    const auto data = map::feditor_data_dir(root), base = data / "cortado";
    fs::path to = base / live.filename();
    for (int k = 2; fs::exists(to, ec); ++k) to = base / (live.filename().wstring() + L"_" + std::to_wstring(k));
    fs::create_directories(to, ec);
    if (!move_folder(live, to / "mapa")) {
        fs::remove(to, ec);
        return {};
    }
    for (const char* n : kBeside)
        if (const auto d = data / n / live.filename(); fs::exists(d, ec)) (void)move_folder(d, to / n);
    map::invalidate_map_tile_cache({});
    return to;
}
void put_half_back(const fs::path& root, const fs::path& live, const fs::path& from) {
    std::error_code ec;
    if (from.empty() || fs::exists(live, ec) || !move_folder(from / "mapa", live)) return;
    for (const char* n : kBeside)
        if (const auto d = map::feditor_data_dir(root) / n / live.filename(); fs::exists(from / n, ec) && !fs::exists(d, ec)) (void)move_folder(from / n, d);
    fs::remove(from, ec); // (only when it is empty)
}

// A whole map, not an update nor a piece of one.
void run_new_map(const Options& opt, Job& job) {
    const bool again = g_cut_make.exchange(false);
    const auto live = opt.omsi_root / "maps" / fs::u8path(opt.folder);
    std::error_code ec;
    fs::path half;
    if (again && fs::exists(live / kHalfMade, ec)) {
        half = put_half_aside(opt.omsi_root, live);
        if (half.empty()) {
            job.edit([](Snapshot& s) { s.failed = true, s.error = tr_lit("No se pudo apartar el mapa a medias: cerrá OMSI o la carpeta del mapa y probá de nuevo"); });
            return;
        }
    }
    std::optional<Pending> p;
    if (!fs::exists(live, ec)) p.emplace(job, opt.omsi_root, "hacer", opt.folder, &opt, std::vector<std::pair<std::int32_t, std::int32_t>>{}), p->keep_failed = again;
    {
        Gen g(opt, job);
        (void)g.run();
    }
    if (p && job.snapshot().failed && fs::exists(live / kHalfMade, ec)) p->keep_failed = true; // (the disk was full)
    else if (p && !job.closing()) fs::remove(live / kHalfMade, ec);
    put_half_back(opt.omsi_root, live, half);
}

} // namespace

static std::shared_ptr<void> note_pending(Job& job, const fs::path& root, const char* what, const std::string& folder, const Options* opt, const std::vector<std::pair<std::int32_t, std::int32_t>>& tiles) {
    return std::make_shared<Pending>(job, root, what, folder, opt, tiles);
}

// The marks an enlargement leaves in its working folder, for when it is cut: whose it is, and what it is about to move.
static bool mark_extension(const fs::path& stage, const fs::path& map_dir, const fs::path& sco_dir) {
    return write_bytes(stage / "trabajo.txt", this_process() + "mapa " + path_utf8(map_dir.filename()) + "\ncasas " + path_utf8(sco_dir.parent_path().filename()) + '\t' + path_utf8(sco_dir.filename()) + '\n');
}

void undo_cut_extensions(const fs::path& root) {
    std::error_code ec;
    std::vector<fs::path> dirs;
    for (const auto& d : fs::directory_iterator(root / ".feditor", ec))
        if (d.path().filename().wstring().rfind(L"ampliar_", 0) == 0) dirs.push_back(d.path());
    for (const auto& stage : dirs) {
        DWORD pid = 0;
        unsigned long long since = 0;
        std::string folder;
        std::vector<std::string> houses;
        std::istringstream mark(read_bytes(stage / "trabajo.txt"));
        for (std::string line; std::getline(mark, line);) {
            std::istringstream s(line);
            std::string k;
            s >> k;
            if (k == "proceso") s >> pid >> since;
            else if (k == "mapa") folder = line_rest(line);
            else if (k == "casas") houses = line_parts(line_rest(line));
        }
        if (!pid || !plain_name(folder) || still_at_it(pid, since)) continue;
        const auto live = root / "maps" / fs::u8path(folder);
        bool in_map = false, left = false;
        if (const auto moves = read_bytes(stage / "mudanza.txt"); !moves.empty() && fs::exists(live, ec)) {
            const auto g = map::load_global_map(live / "global.cfg");
            if (!g) continue; // (nobody knows which are in it)
            std::istringstream all(moves);
            for (std::string line; std::getline(all, line);) { // x y, whether there was one, from, to
                const auto v = line_parts(line);
                if (v.size() != 4) continue;
                std::istringstream s(v[0]);
                std::int32_t x = 0, y = 0;
                if (!(s >> x >> y)) continue;
                if (map::get_kachel_index_with_coord(*g, x, y) >= 0) {
                    in_map = true;
                    continue;
                }
                const auto a = fs::u8path(v[2]), b = fs::u8path(v[3]);
                if (!inside(a) || !inside(b)) continue;
                const auto from = stage / a, to = live / b;
                fs::path was = to;
                was += L".antes_de_ampliar";
                const bool had = v[1] == "1";
                // it had been moved (one that was there is only not the old one while that one waits beside it)
                if (!fs::exists(from, ec) && fs::exists(to, ec) && (!had || fs::exists(was, ec))) {
                    fs::remove(to, ec);
                    if (fs::exists(to, ec)) left = true;
                }
                if (had && !fs::exists(to, ec) && fs::exists(was, ec)) fs::rename(was, to, ec);
            }
            if (!in_map && !left)
                if (const auto was = read_bytes(stage / "receta_antes.txt"); !was.empty() && was != read_bytes(live / kRecipe)) left = !replace_file(live / kRecipe, was);
            map::invalidate_map_tile_cache({});
            log::warn("routegen: " + folder + ": an enlargement was cut while it was put into the map: " + (in_map ? "it is in" : left ? "not all of it could be taken out" : "taken out again"));
        }
        if (left) continue; // (a file in use: another time)
        if (!in_map && houses.size() == 2 && library_name(houses[0]) && plain_name(houses[1]) && houses[1].rfind("mas_", 0) == 0)
            fs::remove_all(root / "Sceneryobjects" / fs::u8path(houses[0]) / fs::u8path(houses[1]), ec);
        fs::remove_all(stage, ec);
    }
}

std::vector<CutJob> cut_jobs(const fs::path& root) {
    std::vector<CutJob> v;
    if (root.empty()) return v;
    undo_cut_extensions(root);
    std::error_code ec;
    std::vector<fs::path> files;
    for (const auto& d : fs::directory_iterator(root / ".feditor", ec)) {
        const auto n = d.path().filename().wstring();
        if (n.rfind(L"retomar_", 0) == 0 && d.path().extension() == L".txt") files.push_back(d.path());
    }
    for (const auto& f : files) {
        CutFile c;
        if (!read_cut(f, c)) continue;
        if (still_at_it(c.pid, c.since)) continue;
        const auto live = root / "maps" / fs::u8path(c.job.folder);
        bool over = false;
        if (c.job.kind == CutJob::make) over = fs::exists(live, ec) && !fs::exists(live / kHalfMade, ec); // (another map by now)
        else {
            if (c.job.kind == CutJob::update) bring_back(live);
            over = !fs::exists(live / kRecipe, ec);
            if (c.job.kind == CutJob::extend && !over)
                if (const auto g = map::load_global_map(live / "global.cfg")) {
                    std::erase_if(c.job.tiles, [&](const auto& k) { return map::get_kachel_index_with_coord(*g, k.first, k.second) >= 0; });
                    over = c.job.tiles.empty();
                }
        }
        if (c.job.kind == CutJob::make && fs::exists(live / kRecipe, ec)) { // (all of it was there: only its end was missing)
            fs::remove(live / kHalfMade, ec);
            over = true;
        }
        if (over) fs::remove(f, ec);
        else v.push_back(std::move(c.job));
    }
    return v;
}

std::string resume_cut(Job& job, const fs::path& root, const CutJob& c) {
    if (job.running()) return tr_lit("Ya se está generando un mapa: esperá a que termine o detenelo.");
    CutFile f;
    if (!read_cut(c.file, f)) return tr_lit("No se pudo leer lo que se estaba generando");
    const auto live = root / "maps" / fs::u8path(c.folder);
    std::error_code ec;
    if (c.kind == CutJob::make && fs::exists(live, ec)) {
        std::lock_guard<std::mutex> lk(g_upd_mu);
        if (!g_upd_open.empty() && fs::equivalent(g_upd_open, live, ec)) return tr_lit("Tenés abierto ese mapa a medias: abrí otro y volvé a probar.");
        if (map::workspace_open_elsewhere(live)) return tr_lit("El mapa está abierto en otra ventana de Feditor: cerrala primero.");
    }
    {
        std::lock_guard<std::mutex> lk(g_cut_mu);
        g_cut_file = c.file;
    }
    f.opt.omsi_root = root;
    bool on = false;
    if (c.kind == CutJob::extend) on = start_extension(job, {root, live, c.tiles, f.opt.lines, f.opt.gtfs_zip, static_cast<int>(f.opt.lines.empty() ? 0 : c.tiles.size())});
    else if (c.kind == CutJob::update) on = start_update(job, f.opt);
    else {
        g_cut_make = true;
        on = job.start(f.opt);
        if (!on) g_cut_make = false;
    }
    if (on) return {};
    std::lock_guard<std::mutex> lk(g_cut_mu);
    g_cut_file.clear();
    return tr_lit("Ya se está generando un mapa: esperá a que termine o detenelo.");
}

void forget_cut(const CutJob& c) {
    std::error_code ec;
    if (c.file.filename().wstring().rfind(L"retomar_", 0) == 0) fs::remove(c.file, ec);
}
