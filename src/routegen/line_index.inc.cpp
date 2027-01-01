// Part of osm_data.cpp: the bus lines of a whole country (line_index.hpp).

namespace {

// ---- a .zip on a server, read by pieces ----

std::uint64_t le(const std::string& s, std::size_t at, int bytes) { // little endian; 0 past the end
    std::uint64_t v = 0;
    for (int i = bytes - 1; i >= 0; --i) {
        const std::size_t k = at + static_cast<std::size_t>(i);
        v = (v << 8) | (k < s.size() ? static_cast<unsigned char>(s[k]) : 0u);
    }
    return v;
}

enum FileState { kWaiting = 0, kRead = 1, kSilent = 2, kNothing = 3 };

struct FarZip {
    struct Item {
        int method = 0;
        std::uint64_t packed = 0, size = 0, at = 0;
    };
    static constexpr std::uint64_t kTail = 32768; // (holds the directory, and most of the small files whole)
    std::string url;
    std::string tail;
    std::uint64_t size = 0, got = 0;
    std::map<std::string, Item> items;
    bool cut = false; // an answer that came short, or none: it says nothing about the file itself

    http::HttpResponse get(const std::string& range) {
        auto r = http::http_get(widen(url), L"Range: bytes=" + widen(range) + L"\r\n" + kUa);
        got += r.body.size();
        return r;
    }
    std::string bytes(std::uint64_t at, std::uint64_t n) {
        if (at >= size) return {};
        n = (std::min)(n, size - at);
        const std::uint64_t from = size - tail.size();
        if (at >= from) return tail.substr(static_cast<std::size_t>(at - from), static_cast<std::size_t>(n));
        const auto r = get(std::to_string(at) + "-" + std::to_string(at + n - 1));
        if (r.status != 206 || r.body.size() < n) cut = true;
        if (r.status != 206) return {};
        return std::string(r.body.begin(), r.body.end());
    }
    int open() {
        const auto r = get("-" + std::to_string(kTail));
        if (r.status >= 400 && r.status < 500 && r.status != 408 && r.status != 429) return kNothing;
        if ((r.status != 206 && r.status != 200) || r.body.empty()) return kSilent;
        tail.assign(r.body.begin(), r.body.end());
        size = (std::max)(r.content_length, static_cast<std::uint64_t>(tail.size()));
        // (a server that only gives whole files: http_get keeps 48 MB of a large one; less than that, the connection was cut)
        if (r.status == 200 && size != tail.size()) return tail.size() < (48u << 20) ? kSilent : kNothing;
        if (r.status == 206 && tail.size() < (std::min)(kTail, size)) return kSilent; // (cut short)
        if (directory()) return kRead;
        return cut ? kSilent : kNothing;
    }
    bool directory() {
        const auto k = tail.rfind(std::string("PK\x05\x06", 4));
        if (k == std::string::npos) return false;
        std::uint64_t length = le(tail, k + 12, 4), at = le(tail, k + 16, 4);
        if (at == 0xFFFFFFFFull || length == 0xFFFFFFFFull || le(tail, k + 10, 2) == 0xFFFFull) { // (zip64)
            const auto l = tail.rfind(std::string("PK\x06\x07", 4), k);
            if (l == std::string::npos) return false;
            const std::string e = bytes(le(tail, l + 8, 8), 56);
            if (e.size() < 56) return false;
            length = le(e, 40, 8), at = le(e, 48, 8);
        }
        if (length > (4ull << 20)) return false;
        const std::string d = bytes(at, length);
        if (cut) return false;
        for (std::size_t p = 0; p + 46 <= d.size() && d.compare(p, 4, "PK\x01\x02", 4) == 0;) {
            Item i;
            i.method = static_cast<int>(le(d, p + 10, 2));
            i.packed = le(d, p + 20, 4), i.size = le(d, p + 24, 4), i.at = le(d, p + 42, 4);
            const std::size_t name_n = static_cast<std::size_t>(le(d, p + 28, 2)), extra_n = static_cast<std::size_t>(le(d, p + 30, 2)),
                              note_n = static_cast<std::size_t>(le(d, p + 32, 2));
            std::string name = lower(d.substr(p + 46, name_n));
            const std::size_t end = p + 46 + name_n + extra_n;
            for (std::size_t q = p + 46 + name_n; q + 4 <= end; q += 4 + static_cast<std::size_t>(le(d, q + 2, 2))) {
                if (le(d, q, 2) != 1) continue;
                std::size_t y = q + 4;
                for (std::uint64_t* v : {&i.size, &i.packed, &i.at})
                    if (*v == 0xFFFFFFFFull) *v = le(d, y, 8), y += 8;
            }
            if (const auto s = name.rfind('/'); s != std::string::npos) name.erase(0, s + 1);
            items[name] = i;
            p = end + note_n;
        }
        return !items.empty();
    }
    std::string unpack(const std::string& name, std::uint64_t most) { // "": not there, over `most` bytes packed, or no answer
        const auto it = items.find(name);
        if (it == items.end() || it->second.packed > most || it->second.size > (400ull << 20) || it->second.size > it->second.packed * 1032 + 1024) return {};
        const Item& i = it->second;
        std::string b = bytes(i.at, 30 + i.packed + 600); // (its header there says how long it is itself)
        if (b.size() < 30 || b.compare(0, 4, "PK\x03\x04", 4) != 0) return {};
        const std::size_t from = 30 + static_cast<std::size_t>(le(b, 26, 2) + le(b, 28, 2)), packed = static_cast<std::size_t>(i.packed);
        if (from + packed > b.size()) b = bytes(i.at, from + packed);
        if (from + packed > b.size()) return {};
        if (i.method == 0) return b.substr(from, packed);
        if (i.method != 8) return {};
        std::string o(static_cast<std::size_t>(i.size), '\0'); // (no further than the size it says, whatever is in there)
        const std::size_t n = tinfl_decompress_mem_to_mem(o.data(), o.size(), b.data() + from, packed, 0);
        if (n == TINFL_DECOMPRESS_MEM_TO_MEM_FAILED) return {};
        o.resize(n);
        return o;
    }
};

// ---- the lines of a file ----

struct Entry {
    IndexLine l;
    std::string key;  // ref_key of its number
    std::string text; // " 60 f barracas tigre micro omnibus norte ": every word of it
    std::size_t who = 0; // where its company and its place begin there
    std::uint64_t same = 0, firm = 0; // the same line in another file; the same number of the same company
};

std::uint64_t hash_of(const std::string& s) {
    std::uint64_t h = 1469598103934665603ull;
    for (const char c : s) h = (h ^ static_cast<unsigned char>(c)) * 1099511628211ull;
    return h;
}

void set_words(Entry& x, const Feed& f) {
    x.key = ref_key(x.l.ref);
    if (x.key.empty()) x.key = no_accents(x.l.ref);
    x.text = " ";
    for (const auto& w : tokens(x.l.ref + " " + x.l.name)) x.text += w + " ";
    x.who = x.text.size() - 1;
    for (const auto& w : tokens(x.l.op + " " + x.l.zone + " " + f.provider)) x.text += w + " ";
    std::string name;
    for (const auto& w : tokens(x.l.name)) name += w;
    x.firm = hash_of(x.key + "|" + no_accents(x.l.op.empty() ? f.provider : x.l.op));
    x.same = says_where(name, 10) ? hash_of(x.key + "~" + name) : x.firm;
}

// The rows of a table in memory: the wanted columns, trimmed.
template <class F> void rows_of(const std::string& text, const std::vector<std::string>& cols, F&& f) {
    const char *p = text.data(), *e = p + text.size();
    if (text.compare(0, 3, "\xEF\xBB\xBF") == 0) p += 3;
    std::vector<int> want;
    std::vector<std::string> v(cols.size());
    for (bool first = true; p < e;) {
        const auto r = csv_row(p, e);
        if (first) {
            first = false;
            for (const auto& h : r) {
                const auto k = std::find(cols.begin(), cols.end(), trimmed(h));
                want.push_back(k == cols.end() ? -1 : static_cast<int>(k - cols.begin()));
            }
            continue;
        }
        if (r.size() == 1 && r[0].empty()) continue;
        for (auto& s : v) s.clear();
        for (std::size_t i = 0; i < r.size() && i < want.size(); ++i)
            if (want[i] >= 0) v[static_cast<std::size_t>(want[i])] = trimmed(r[i]);
        f(v);
    }
}

// Which part of the country a line is of. Buenos Aires' file says who rules each: the nation (JN: the capital and its
// suburbs), the province (JP) or a town (JM and the town).
std::string zone_of(const std::string& longy, const Feed& f) {
    static const auto& kTown = *new const std::map<std::string, const char*>{ // (never freed: a thread may still read it at the exit)
        {"ALBR", "Almirante Brown"}, {"AVEL", "Avellaneda"}, {"GNSM", "General San Martín"}, {"ITUZ", "Ituzaingó"}, {"JUNI", "Junín"},
        {"LANU", "Lanús"}, {"LDZM", "Lomas de Zamora"}, {"LMTZ", "La Matanza"}, {"LPLA", "La Plata"}, {"MERL", "Merlo"},
        {"MORN", "Morón"}, {"QUIL", "Quilmes"}, {"SIDR", "San Isidro"}, {"SMIG", "San Miguel"}, {"TIGR", "Tigre"}};
    if (f.id == "mdb-1220" && longy.size() > 6) {
        if (longy.rfind("JNAMBA", 0) == 0) return "Ciudad y Gran Buenos Aires";
        if (longy.rfind("JPBSAS", 0) == 0) return "Provincia de Buenos Aires";
        if (longy.rfind("JM", 0) == 0)
            if (const auto t = kTown.find(longy.substr(2, 4)); t != kTown.end()) return std::string(t->second) + ", Buenos Aires";
    }
    return f.place;
}

// get: a table of the file, unpacked, unless it is over so many bytes packed. False: it lists no lines.
bool lines_out_of(const std::function<std::string(const char*, std::uint64_t)>& get, const Feed& f, std::vector<Entry>& out) {
    const std::string routes = get("routes.txt", 8ull << 20);
    if (routes.empty()) return false;
    std::map<std::string, std::string> agency; // (one alone may go without an id)
    rows_of(get("agency.txt", 2ull << 20), {"agency_id", "agency_name"}, [&](const auto& r) { agency[r[0]] = r[1]; });
    std::vector<std::pair<std::string, IndexLine>> v; // route id, line
    std::size_t lack = 0;
    rows_of(routes, {"route_id", "route_short_name", "route_long_name", "route_type", "agency_id", "route_desc"}, [&](const auto& r) {
        if (!bus_type(r[3])) return;
        IndexLine l;
        std::tie(l.ref, l.name) = route_name(number_of_route(r[1], r[0], r[2]), r[2], r[5]);
        if (l.ref.empty()) return;
        const auto a = agency.find(r[4]);
        l.op = short_text(a != agency.end() ? a->second : agency.size() == 1 ? agency.begin()->second : std::string());
        l.zone = short_text(zone_of(r[2], f));
        lack += !says_where(l.name);
        v.emplace_back(r[0], std::move(l));
    });
    if (lack * 4 > v.size()) { // (not a word of where they go: what their signs say, where that is not much to read)
        // (several lines of one company with one number, as in Britain's files: only their signs tell them apart)
        std::set<std::pair<std::string, std::string>> once;
        std::size_t twins = 0;
        for (const auto& [id, l] : v) twins += !says_where(l.name) && !once.emplace(l.ref, l.op).second;
        const std::uint64_t most = twins >= 10 ? 14ull << 20 : 1500000;
        std::map<std::string, std::vector<std::string>> heads;
        for (const auto& [id, l] : v)
            if (!says_where(l.name)) heads[id];
        rows_of(get("trips.txt", most), {"route_id", "trip_headsign"}, [&](const auto& r) {
            const auto h = heads.find(r[0]);
            if (h != heads.end() && !r[1].empty() && h->second.size() < 2 && std::find(h->second.begin(), h->second.end(), r[1]) == h->second.end()) h->second.push_back(r[1]);
        });
        for (auto& [id, l] : v)
            if (const auto h = heads.find(id); h != heads.end() && !h->second.empty()) l.name = short_text(h->second[0] + (h->second.size() > 1 ? " - " + h->second[1] : ""));
    }
    std::set<std::tuple<std::string, std::string, std::string, std::string>> had;
    for (auto& [id, l] : v) {
        if (!had.emplace(l.ref, l.name, l.op, l.zone).second) continue;
        Entry x;
        x.l = std::move(l);
        set_words(x, f);
        out.push_back(std::move(x));
    }
    return true;
}

int read_far(const Feed& f, std::uint64_t& size, std::uint64_t& got, std::vector<Entry>& out) {
    FarZip z;
    z.url = f.url;
    if (z.url.empty()) { // (the first .zip of its page)
        const auto page = http::http_get(widen(f.page), kUa);
        if (page.status == 0 || page.status >= 500) return kSilent;
        z.url = zip_on_page(std::string(page.body.begin(), page.body.end()));
        if (z.url.empty()) return kNothing;
    }
    const int st = z.open();
    bool good = false;
    if (st == kRead) good = lines_out_of([&](const char* n, std::uint64_t most) { return z.unpack(n, most); }, f, out);
    size = z.size, got += z.got;
    if (z.cut) return kSilent; // (also with its lines: without its company's name, or where they go)
    return st != kRead || good ? st : z.items.count("routes.txt") ? kSilent : kNothing;
}

// ---- the files of a country ----

// Through a .part: never half a file, not even with two threads at it.
void write_whole(const fs::path& file, const std::string& text) {
    static std::mutex one;
    std::lock_guard<std::mutex> lk(one);
    std::error_code ec;
    fs::create_directories(file.parent_path(), ec);
    auto part = file;
    part += ".part";
    {
        std::ofstream out(part, std::ios::binary);
        out.write(text.data(), static_cast<std::streamsize>(text.size()));
        if (!out.flush()) return;
    }
    fs::rename(part, file, ec);
}

// The ones in the Mobility Database's catalogue, then the ones only Transitous has (a list kept by volunteers).
std::vector<Feed> country_files(const fs::path& cache, const std::string& cc, std::string& err) {
    std::vector<Feed> out;
    std::set<std::string> ids, urls; // (the same file in both)
    const auto bare = [](std::string u) {
        u = lower(std::move(u));
        if (const auto k = u.find("://"); k != std::string::npos) u.erase(0, k + 3);
        if (u.rfind("www.", 0) == 0) u.erase(0, 4);
        while (!u.empty() && u.back() == '/') u.pop_back();
        return u;
    };
    const std::string t = catalogue_text(cache);
    rows_of(t, {"id", "data_type", "status", "location.country_code", "location.municipality", "location.subdivision_name", "provider", "name", "urls.direct_download",
                "urls.authentication_type", "urls.latest", "urls.license"},
            [&](const auto& r) {
                if (r[1] != "gtfs" || r[2] == "deprecated" || r[3] != cc) return;
                if (std::any_of(std::begin(kOwn), std::end(kOwn), [&](const Own& o) { return *o.twin && r[0] == o.twin; })) return;
                Feed f;
                f.id = r[0];
                f.url = !r[10].empty() ? r[10] : r[9].empty() || r[9] == "0" ? r[8] : std::string();
                if (f.url.empty()) return;
                f.provider = r[6] + (r[7].empty() ? "" : " (" + r[7] + ")");
                f.place = r[4] + (r[5].empty() || r[5] == r[4] ? "" : (r[4].empty() ? "" : ", ") + r[5]);
                f.license = r[11];
                f.old = r[2] == "inactive";
                ids.insert(f.id);
                if (!r[8].empty()) urls.insert(bare(r[8]));
                out.push_back(std::move(f));
            });
    for (const auto& o : kOwn)
        if (cc == o.cc && !*o.url) { // (the others are in the second list)
            Feed f;
            f.id = o.id, f.provider = o.provider, f.place = o.place, f.page = o.page, f.license = o.license;
            out.push_back(std::move(f));
        }
    const std::string low = lower(cc);
    const fs::path file = cache / "indice" / ("fuentes_" + low + ".json");
    std::error_code ec;
    const auto when = fs::last_write_time(file, ec);
    std::string j;
    if (!ec) {
        std::ifstream in(file, std::ios::binary);
        j.assign(std::istreambuf_iterator<char>(in), {});
    }
    if (ec || fs::file_time_type::clock::now() - when > std::chrono::hours(24 * 14)) {
        const auto r = http::http_get(widen("https://raw.githubusercontent.com/public-transport/transitous/main/feeds/" + low + ".json"), kUa);
        if (r.status == 200 || r.status == 404) {
            j = r.status == 200 ? std::string(r.body.begin(), r.body.end()) : "{}";
            write_whole(file, j);
        }
    }
    Reader r{j.data(), j.data() + j.size()};
    if (!j.empty())
        r.object([&](const std::string& key) {
            if (key != "sources") return r.skip();
            r.array([&] {
                std::string name, spec = "gtfs", url, twin, license;
                bool skip = false;
                r.object([&](const std::string& k) {
                    r.ws();
                    const bool text = r.p < r.e && *r.p == '"';
                    if (k == "name" && text) name = r.str();
                    else if (k == "spec" && text) spec = r.str();
                    else if (k == "url" && text) url = r.str();
                    else if (k == "mdb-id") twin = text ? r.str() : "mdb-" + std::to_string(r.inum());
                    else if (k == "skip") skip = r.p < r.e && *r.p == 't', r.skip();
                    else if (k == "license" && !text && r.p < r.e && *r.p == '{')
                        r.object([&](const std::string& lk) { lk == "spdx-identifier" ? void(license = r.str()) : r.skip(); });
                    else r.skip();
                });
                if (r.bad || skip || name.empty() || spec != "gtfs" || (!twin.empty() && ids.count(twin)) || (!url.empty() && urls.count(bare(url)))) return;
                Feed f;
                f.id = low + "_" + name;
                f.url = "https://api.transitous.org/gtfs/" + url_escape(f.id) + ".gtfs.zip";
                f.license = license;
                f.provider = name;
                for (char& c : f.provider)
                    if (c == '-' || c == '_') c = ' ';
                if (f.provider.rfind("dft bods ", 0) == 0) f.provider.erase(0, 9);
                for (std::size_t i = 0; i < f.provider.size(); ++i) // ("east anglia")
                    if ((i == 0 || f.provider[i - 1] == ' ') && f.provider[i] >= 'a' && f.provider[i] <= 'z') f.provider[i] = static_cast<char>(f.provider[i] - 32);
                if (f.provider != "DELFI") f.place = f.provider; // (it says the region; that one is all of Germany)
                for (const auto& o : kOwn)
                    if (f.url == o.url) f.provider = o.provider, f.place = o.place, f.page = o.page, f.license = o.license;
                if (ids.insert(f.id).second) out.push_back(std::move(f));
            });
        });
    std::stable_partition(out.begin(), out.end(), [](const Feed& f) { return !f.old; });
    if (out.empty() && t.empty()) err = tr_lit("No se pudo bajar el catálogo de transporte (sin conexión?)");
    return out;
}

int today() { return static_cast<int>(std::chrono::duration_cast<std::chrono::hours>(std::chrono::system_clock::now().time_since_epoch()).count() / 24); }

std::vector<std::string> read_recent(const fs::path& cache) {
    std::ifstream in(cache / "indice" / "paises.txt", std::ios::binary);
    std::vector<std::string> v;
    for (std::string l; v.size() < 6 && std::getline(in, l);)
        if (l = trimmed(l); l.size() == 2) v.push_back(l);
    return v;
}

} // namespace

// ---- the finder ----

struct LineFinder::State {
    struct File {
        std::shared_ptr<const Feed> feed;
        std::uint64_t size = 0;
        int day = 0; // when it was read, since 1970
        int state = kWaiting;
        std::shared_ptr<const std::vector<Entry>> lines;
    };
    std::mutex mu; // of what follows
    std::condition_variable cv;
    fs::path cache, zip;
    std::string cc, text, zone, error;
    std::vector<File> files;
    int left = 0;  // of the reading under way
    int asked = 0; // one more with every change in what the answer depends on
    std::uint64_t got = 0;
    bool quit = false, started = false, reading = false, stopped = false, first = false;
    std::shared_ptr<std::atomic<bool>> off; // ends the reading under way
    std::string osm_of; // the question OpenStreetMap was asked
    bool osm_go = false; // the button was pressed: what one types is sent to no one by itself
    int osm_state = 0;
    std::vector<LineVariant> osm;

    mutable std::mutex shown_mu; // (the window never waits for the rest)
    std::shared_ptr<const View> shown = std::make_shared<View>();
    std::shared_ptr<const Countries> lands = std::make_shared<Countries>();
};

namespace {
using FinderState = LineFinder::State;

constexpr const char* kIndexHead = "feditor-lineas 3"; // (3: coaches, and lines of one number told apart)
fs::path index_file(const fs::path& cache, const std::string& cc) { return cache / "indice" / (cc + ".tsv"); }

std::vector<FinderState::File> load_index(const fs::path& cache, const std::string& cc) {
    std::vector<FinderState::File> out;
    std::ifstream in(index_file(cache, cc), std::ios::binary);
    std::string l;
    if (!std::getline(in, l) || l != kIndexHead) return out;
    std::shared_ptr<std::vector<Entry>> lines;
    std::vector<std::string> c;
    while (std::getline(in, l)) {
        c.clear();
        for (std::size_t a = 0, b; a <= l.size(); a = b + 1) {
            b = (std::min)(l.find('\t', a), l.size());
            c.push_back(l.substr(a, b - a));
        }
        if (c[0] == "F" && c.size() >= 11) {
            auto f = std::make_shared<Feed>();
            f->id = c[1], f->provider = c[2], f->place = c[3], f->url = c[4], f->page = c[5], f->license = c[6], f->old = c[7] == "1";
            FinderState::File x;
            x.size = std::strtoull(c[8].c_str(), nullptr, 10);
            x.day = std::atoi(c[9].c_str());
            x.state = std::atoi(c[10].c_str());
            x.feed = std::move(f);
            lines = nullptr;
            if (x.state == kRead) x.lines = lines = std::make_shared<std::vector<Entry>>();
            out.push_back(std::move(x));
        } else if (c[0] == "L" && c.size() >= 5 && lines) {
            Entry x;
            x.l = {c[1], c[2], c[3], c[4]};
            set_words(x, *out.back().feed);
            lines->push_back(std::move(x));
        }
    }
    return out;
}

void save_index(FinderState& s, const std::string& cc) {
    static std::mutex one; // (at a time)
    std::lock_guard<std::mutex> only(one);
    std::vector<FinderState::File> v;
    fs::path file;
    {
        std::lock_guard<std::mutex> lk(s.mu);
        if (s.cc != cc || s.files.empty()) return;
        v = s.files, file = index_file(s.cache, cc);
    }
    const auto flat = [](std::string t) {
        for (char& c : t)
            if (static_cast<unsigned char>(c) < 32) c = ' ';
        return t;
    };
    std::error_code ec;
    fs::create_directories(file.parent_path(), ec);
    auto part = file;
    part += ".part";
    {
        std::ofstream out(part, std::ios::binary);
        out << kIndexHead << '\n';
        for (const auto& x : v) {
            const Feed& f = *x.feed;
            const int state = x.lines ? static_cast<int>(kRead) : x.state; // (one that did not answer today keeps what it said before)
            if (state != kRead && state != kNothing) continue;
            out << "F\t" << f.id << '\t' << flat(f.provider) << '\t' << flat(f.place) << '\t' << flat(f.url) << '\t' << flat(f.page) << '\t' << flat(f.license) << '\t' << (f.old ? 1 : 0)
                << '\t' << x.size << '\t' << x.day << '\t' << state << '\n';
            if (x.lines)
                for (const auto& e : *x.lines) out << "L\t" << e.l.ref << '\t' << e.l.name << '\t' << e.l.op << '\t' << e.l.zone << '\n';
        }
        if (!out.flush()) return; // (a full disk is only told of here)
    }
    fs::rename(part, file, ec);
}

// Reads a country (or the user's own file) into `s`, until `off`.
void read_files(std::shared_ptr<FinderState> s, std::shared_ptr<std::atomic<bool>> off) {
    using File = FinderState::File;
    const auto post = [&](const std::function<void()>& f) {
        std::lock_guard<std::mutex> lk(s->mu);
        if (*off || s->quit) return;
        f();
        ++s->asked;
        s->cv.notify_all();
    };
    fs::path cache, zip;
    std::string cc;
    bool fresh = false;
    {
        std::lock_guard<std::mutex> lk(s->mu);
        cache = s->cache, zip = s->zip, cc = s->cc, fresh = s->files.empty();
    }
    if (!zip.empty()) {
        auto f = std::make_shared<Feed>();
        f->id = path_utf8(zip), f->provider = path_utf8(zip.filename());
        auto v = std::make_shared<std::vector<Entry>>();
        Zip z(zip);
        const bool good = z.ok && lines_out_of([&](const char* n, std::uint64_t most) { return z.whole(n, most); }, *f, *v);
        std::error_code ec;
        File x;
        x.feed = f, x.size = fs::file_size(zip, ec), x.state = good ? kRead : kNothing, x.lines = v;
        if (ec) x.size = 0;
        post([&] {
            s->files = {x};
            s->reading = false;
            if (!good) s->error = z.ok ? tr_lit("Ese .zip no es un GTFS (falta routes.txt)") : tr_lit("No se pudo abrir el archivo GTFS (.zip)");
        });
        return;
    }
    if (fresh) {
        auto kept = load_index(cache, cc);
        post([&] { s->first = kept.empty(), s->files = std::move(kept); });
        auto last = read_recent(cache);
        std::erase(last, cc);
        last.insert(last.begin(), cc);
        std::string text;
        for (const auto& c : last) text += c + '\n';
        write_whole(cache / "indice" / "paises.txt", text);
        std::lock_guard<std::mutex> lk(s->shown_mu);
        auto now = std::make_shared<LineFinder::Countries>(*s->lands);
        now->recent = std::move(last);
        s->lands = std::move(now);
    }
    if (*off) return;
    std::string err;
    auto feeds = country_files(cache, cc, err);
    std::vector<std::pair<std::size_t, std::shared_ptr<const Feed>>> todo; // (in State::files, which stays as it is until off)
    const int day = today();
    post([&] {
        s->error = err;
        if (!feeds.empty()) {
            std::map<std::string, File> had;
            for (auto& x : s->files) had.emplace(x.feed->id, std::move(x));
            s->files.clear();
            for (auto& f : feeds) {
                File x;
                if (const auto h = had.find(f.id); h != had.end()) x = std::move(h->second), had.erase(h);
                x.feed = std::make_shared<Feed>(std::move(f));
                s->files.push_back(std::move(x));
            }
        }
        for (std::size_t i = 0; i < s->files.size(); ++i) {
            auto& x = s->files[i];
            if (x.state == kSilent) x.state = kWaiting;
            if (x.state == kWaiting || day - x.day > 30) todo.emplace_back(i, x.feed);
        }
        s->left = static_cast<int>(todo.size());
        s->reading = !todo.empty();
    });
    if (todo.empty()) return;
    std::atomic<std::size_t> next{0};
    std::mutex saving;
    auto saved = std::chrono::steady_clock::now();
    std::vector<std::thread> crew;
    for (int k = 0; k < 6; ++k)
        crew.emplace_back([&] {
            for (std::size_t i; !*off && (i = next++) < todo.size();) {
                const std::size_t at = todo[i].first;
                const Feed& feed = *todo[i].second;
                std::uint64_t size = 0, got = 0;
                auto v = std::make_shared<std::vector<Entry>>();
                const auto read = [&]() -> int {
                    v->clear();
                    try {
                        return read_far(feed, size, got, *v);
                    } catch (const std::exception&) { // (no memory for it: nothing of a thread's may get out)
                        v->clear();
                        return kSilent;
                    }
                };
                int st = read();
                if (st == kSilent && !*off) { // (once more: a busy server, a connection cut)
                    std::this_thread::sleep_for(std::chrono::milliseconds(1500));
                    st = read();
                }
                post([&] {
                    auto& x = s->files[at];
                    if (st == kRead) x.lines = v, x.size = size;
                    if (st != kSilent) x.day = day;
                    x.state = st == kNothing && x.lines ? static_cast<int>(kRead) : st;
                    s->got += got;
                    --s->left;
                });
                std::unique_lock<std::mutex> lk(saving, std::try_to_lock);
                if (lk && std::chrono::steady_clock::now() - saved > std::chrono::seconds(20)) save_index(*s, cc), saved = std::chrono::steady_clock::now();
            }
        });
    for (auto& t : crew) t.join();
    save_index(*s, cc);
    post([&] { s->reading = false; });
}

// What was typed, ready to be compared.
struct Question {
    std::string want;                // ref_key of it
    std::vector<std::string> needle; // its words, as they are in Entry::text
    std::vector<std::string> digits;
    bool plain = true;               // no word in it: a number, "8a", "M41"
    explicit Question(const std::string& text) : want(ref_key(text)) {
        for (const auto& w : tokens(text)) {
            const bool number = is_digit(w[0]), whole = number || w.size() < 3;
            needle.push_back(" " + w + (whole ? " " : ""));
            if (number) digits.push_back(w);
            plain = plain && whole;
        }
    }
    [[nodiscard]] int rank(const Entry& x) const { // see LineHit::rank
        if (want.empty()) return 1;
        if (x.key == want) return 0;
        if (x.key.size() > want.size() && x.key.compare(0, want.size(), want) == 0) {
            const char next = x.key[want.size()];
            if (is_digit(want.back()) ? !is_digit(next) : is_digit(next) || next == 'r') return 1;
        }
        for (const auto& n : needle)
            if (x.text.find(n) == std::string::npos) return 9;
        for (const auto& d : digits)
            if (x.key.compare(0, d.size(), d) == 0 && (x.key.size() == d.size() || !is_digit(x.key[d.size()]))) return 2;
        for (const auto& n : needle)
            if (x.text.find(n, x.who) == std::string::npos) return 4;
        return 3;
    }
};

// The lines that fit, each once, company by company.
void look(const std::vector<FinderState::File>& files, const fs::path& cache, const fs::path& zip, LineFinder::View& v) {
    struct Hit {
        int rank;
        std::size_t file;
        const Entry* e;
    };
    std::vector<Hit> all;
    Question q(v.text);
    const auto go = [&] {
        int best = 9;
        for (std::size_t i = 0; i < files.size(); ++i)
            if (files[i].lines)
                for (const auto& e : *files[i].lines)
                    if (const int k = q.rank(e); k < 9) all.push_back({k, i, &e}), best = (std::min)(best, k);
        if (q.plain && best <= 1) std::erase_if(all, [](const Hit& h) { return h.rank > 1; }); // ("12" is not the "Puente 12")
    };
    go();
    if (all.empty() && q.plain && !q.want.empty() && base_of(q.want) != q.want) { // (no "60z": the other ones of the 60)
        q = Question(base_of(q.want));
        go();
        for (auto& h : all) h.rank = 2;
    }
    std::vector<signed char> here(files.size(), -1);
    const auto on_disk = [&](std::size_t i) {
        std::error_code ec;
        if (here[i] < 0) here[i] = !zip.empty() || fs::exists(feed_file(*files[i].feed, cache), ec);
        return here[i] > 0;
    };
    const auto worth = [&](const Hit& h) { return std::tuple(files[h.file].feed->old, !on_disk(h.file), files[h.file].size); };
    std::unordered_map<std::uint64_t, std::size_t> told; // company and number -> a file that says where it goes
    for (const auto& h : all)
        if (h.e->same != h.e->firm) told.emplace(h.e->firm, h.file);
    std::unordered_map<std::uint64_t, std::vector<Hit>> once; // (all of one file: the one that is worth more)
    for (const auto& h : all) {
        if (h.e->same == h.e->firm)
            if (const auto t = told.find(h.e->firm); t != told.end() && t->second != h.file) continue;
        auto& v1 = once[h.e->same];
        if (v1.empty() || v1[0].file == h.file) {
            if (std::none_of(v1.begin(), v1.end(), [&](const Hit& o) { return o.e->l.name == h.e->l.name && o.e->l.zone == h.e->l.zone; })) v1.push_back(h);
        } else if (worth(h) < worth(v1[0])) {
            v1.assign(1, h);
        }
    }
    std::vector<Hit> keep;
    keep.reserve(once.size());
    for (const auto& [k, v1] : once) keep.insert(keep.end(), v1.begin(), v1.end());
    for (const auto& h : keep)
        if (!h.e->l.zone.empty()) ++v.zones[h.e->l.zone];
    if (!v.zone.empty()) std::erase_if(keep, [&](const Hit& h) { return h.e->l.zone != v.zone; });
    v.found = static_cast<int>(keep.size());
    const auto firm = [&](const Hit& h) -> const std::string& { return h.e->l.op.empty() ? files[h.file].feed->provider : h.e->l.op; };
    std::map<std::pair<std::string, std::string>, int> group; // -> its best rank
    for (const auto& h : keep) {
        const auto it = group.try_emplace({h.e->l.zone, firm(h)}, 9).first;
        it->second = (std::min)(it->second, h.rank);
    }
    struct Row {
        int first;
        const std::pair<std::string, std::string>* who;
        int number;
        Hit h;
    };
    std::vector<Row> rows;
    rows.reserve(keep.size());
    for (const auto& h : keep) {
        const auto g = group.find({h.e->l.zone, firm(h)});
        const int n = std::atoi(h.e->key.c_str());
        rows.push_back({g->second, &g->first, n > 0 ? n : INT_MAX, h});
    }
    std::sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) {
        return std::tie(a.first, *a.who, a.h.rank, a.number, a.h.e->key, a.h.e->l.name) < std::tie(b.first, *b.who, b.h.rank, b.number, b.h.e->key, b.h.e->l.name);
    });
    constexpr std::size_t kMost = 600; // (more than that nobody reads: another word, or the zone)
    for (const auto& r : rows) {
        if (v.hits.size() >= kMost) break;
        const auto& f = files[r.h.file];
        LineHit x;
        x.line = r.h.e->l;
        x.feed = f.feed;
        x.zip = zip;
        x.size = f.size;
        x.here = on_disk(r.h.file);
        x.rank = r.h.rank;
        x.id = f.feed->id + "|" + x.line.ref + "|" + x.line.name + "|" + x.line.op;
        v.hits.push_back(std::move(x));
    }
}

void ask_osm(std::shared_ptr<FinderState> s, std::string of, std::string cc, std::string text) {
    const auto w = std::make_shared<Sweep>();
    search_world(text, cc, w);
    if (const auto words = tokens(text); !words.empty() && is_digit(words[0][0])) // ("37 La Spezia": not the 37 of Rome)
        std::erase_if(w->lines, [&](const LineVariant& l) {
            const std::string all = no_accents(l.ref + " " + l.name + " " + l.op + " " + l.network + " " + l.from + " " + l.to + " " + l.place);
            return std::any_of(words.begin(), words.end(), [&](const std::string& q) { return q.size() >= 3 && !is_digit(q[0]) && all.find(q) == std::string::npos; });
        });
    std::vector<LineVariant> v;
    std::set<std::string> had; // (the way there and the way back)
    for (auto& l : w->lines)
        if (v.size() < 30 && had.insert(no_accents(l.ref + "|" + l.op + "|" + l.place)).second) v.push_back(std::move(l));
    std::lock_guard<std::mutex> lk(s->mu);
    if (s->osm_of != of) return;
    s->osm_state = w->done > 0 ? 2 : 3;
    s->osm = std::move(v);
    ++s->asked;
    s->cv.notify_all();
}

// Answers the last question, again with every file that comes in.
void answer(std::shared_ptr<FinderState> s) {
    int seen = -1;
    std::unique_lock<std::mutex> lk(s->mu);
    for (;;) {
        s->cv.wait(lk, [&] { return s->quit || s->asked != seen; });
        if (s->quit) return;
        seen = s->asked;
        auto v = std::make_shared<LineFinder::View>();
        v->cc = s->cc, v->text = s->text, v->zone = s->zone, v->own = !s->zip.empty();
        v->files = static_cast<int>(s->files.size()), v->left = s->left;
        v->reading = s->reading, v->stopped = s->stopped, v->first = s->first, v->error = s->error;
        v->mb = static_cast<double>(s->got) / 1048576.0;
        const std::string of = s->cc + "|" + s->text;
        if (s->osm_of == of) v->osm_state = s->osm_state, v->osm = s->osm;
        const auto files = s->files;
        const auto cache = s->cache, zip = s->zip;
        lk.unlock();
        for (const auto& f : files) {
            if (f.lines) v->lines += static_cast<int>(f.lines->size());
            if (f.state == kSilent) v->silent.push_back(f.feed->provider);
        }
        look(files, cache, zip, *v);
        lk.lock();
        if (s->quit) return;
        if (s->cc != v->cc || s->zip != zip) continue; // (another country meanwhile)
        {
            std::lock_guard<std::mutex> l2(s->shown_mu);
            s->shown = v;
        }
        const bool lost = v->found == 0 && v->zone.empty() && !v->reading && !v->own && !ref_key(v->text).empty() && s->osm_go && s->osm_of != of;
        // (while files come in, a few answers a second will do)
        if (s->cv.wait_for(lk, std::chrono::milliseconds(lost ? 1 : 150), [&] { return s->quit || (lost ? s->asked != seen : s->text != v->text || s->zone != v->zone || s->cc != v->cc); }))
            continue;
        if (!lost) continue;
        s->osm_of = of, s->osm_state = 1, s->osm.clear();
        ++s->asked;
        std::thread(ask_osm, s, of, v->cc, v->text).detach();
    }
}
} // namespace

LineFinder::LineFinder() : s_(std::make_shared<State>()) {}
LineFinder::~LineFinder() { // (none of its threads holds the exit)
    std::lock_guard<std::mutex> lk(s_->mu);
    s_->quit = true;
    if (s_->off) *s_->off = true;
    s_->cv.notify_all();
}

void LineFinder::start(const fs::path& cache) {
    {
        std::lock_guard<std::mutex> lk(s_->mu);
        s_->cache = cache;
        if (std::exchange(s_->started, true)) return;
    }
    std::thread(answer, s_).detach();
    std::thread([s = s_, cache] { // for the list of countries
        const auto put = [&](const std::function<void(Countries&)>& f) {
            std::lock_guard<std::mutex> lk(s->shown_mu);
            auto now = std::make_shared<Countries>(*s->lands);
            f(*now);
            s->lands = std::move(now);
        };
        put([&](Countries& c) {
            if (c.recent.empty()) c.recent = read_recent(cache);
            c.ready = true;
        });
        std::map<std::string, int> n;
        rows_of(catalogue_text(cache), {"data_type", "status", "location.country_code", "urls.latest"}, [&](const auto& r) {
            if (r[0] == "gtfs" && r[1] != "deprecated" && !r[3].empty()) ++n[r[2]];
        });
        put([&](Countries& c) { c.files = std::move(n); });
    }).detach();
}

void LineFinder::begin(const std::string& cc, const fs::path& zip) {
    std::lock_guard<std::mutex> lk(s_->mu);
    auto& s = *s_;
    if (s.cc == cc && s.zip == zip) return;
    s.cc = cc, s.zip = zip;
    s.osm_go = false;
    s.zone.clear();
    s.files.clear();
    s.got = 0, s.first = false;
    if (s.off) *s.off = true;
    s.off = std::make_shared<std::atomic<bool>>(false);
    s.reading = true, s.stopped = false, s.left = 0;
    s.error.clear();
    ++s.asked;
    s.cv.notify_all();
    auto blank = std::make_shared<View>();
    blank->cc = cc, blank->own = !zip.empty(), blank->reading = true;
    {
        std::lock_guard<std::mutex> l2(s.shown_mu);
        s.shown = std::move(blank);
    }
    std::thread(read_files, s_, s.off).detach();
}
void LineFinder::country(const std::string& cc) { begin(cc, {}); }
void LineFinder::own(const fs::path& zip) { begin({}, zip); }

void LineFinder::ask(const std::string& text, const std::string& zone) {
    std::lock_guard<std::mutex> lk(s_->mu);
    if (s_->text == text && s_->zone == zone) return;
    if (s_->text != text) s_->osm_go = false;
    s_->text = text, s_->zone = zone;
    ++s_->asked;
    s_->cv.notify_all();
}

void LineFinder::try_osm() {
    std::lock_guard<std::mutex> lk(s_->mu);
    if (s_->osm_go) return;
    s_->osm_go = true;
    ++s_->asked;
    s_->cv.notify_all();
}

void LineFinder::retry() {
    std::lock_guard<std::mutex> lk(s_->mu);
    auto& s = *s_;
    if (s.reading || (s.cc.empty() && s.zip.empty())) return;
    if (s.off) *s.off = true;
    s.off = std::make_shared<std::atomic<bool>>(false);
    s.reading = true, s.stopped = false, s.left = 0;
    s.error.clear();
    if (s.osm_state == 3) s.osm_of.clear();
    ++s.asked;
    s.cv.notify_all();
    std::thread(read_files, s_, s.off).detach();
}

void LineFinder::stop() {
    std::lock_guard<std::mutex> lk(s_->mu);
    if (!s_->reading) return;
    if (s_->off) *s_->off = true;
    s_->reading = false, s_->stopped = true;
    ++s_->asked;
    s_->cv.notify_all();
}

void LineFinder::again() {
    std::lock_guard<std::mutex> lk(s_->mu);
    ++s_->asked;
    s_->cv.notify_all();
}

std::shared_ptr<const LineFinder::View> LineFinder::view() const {
    std::lock_guard<std::mutex> lk(s_->shown_mu);
    return s_->shown;
}
std::shared_ptr<const LineFinder::Countries> LineFinder::countries() const {
    std::lock_guard<std::mutex> lk(s_->shown_mu);
    return s_->lands;
}

CityHit where_of(const fs::path& zip) {
    CityHit c;
    Zip z(zip);
    std::vector<double> la, lo;
    if (z.ok)
        z.table("stops.txt", {"stop_lat", "stop_lon"}, [&](const auto& r) {
            const double a = std::strtod(r[0].c_str(), nullptr), b = std::strtod(r[1].c_str(), nullptr);
            if (a != 0 || b != 0) la.push_back(a), lo.push_back(b);
            return true;
        });
    if (la.size() < 2) return c;
    std::sort(la.begin(), la.end()), std::sort(lo.begin(), lo.end());
    const auto part = [](const std::vector<double>& v, double t) { return v[static_cast<std::size_t>(t * static_cast<double>(v.size() - 1))]; };
    c.s = part(la, 0.01), c.n = part(la, 0.99), c.w = part(lo, 0.01), c.e = part(lo, 0.99); // (but for a stray one)
    c.lat = part(la, 0.5), c.lon = part(lo, 0.5);
    return c;
}

std::vector<LineVariant> ways_of(const LineHit& h, const std::string& cc, const fs::path& cache, const std::shared_ptr<Sweep>& s) {
    const auto say = [&](const std::string& now, const std::string& error) {
        std::lock_guard<std::mutex> lk(s->mu);
        s->now = now, s->error = error;
        ++s->version;
    };
    const auto look_in = [&](const fs::path& zip) {
        say(tr_lit("leyendo su recorrido"), {});
        IndexLine l = h.line;
        std::string e;
        auto v = search_gtfs(zip, {}, nullptr, e, &l);
        if (v.empty() && !l.name.empty()) l.name.clear(), v = search_gtfs(zip, {}, nullptr, e, &l); // (renamed since the index was made)
        for (auto& x : v) x.place = l.zone, x.cc = cc;
        return v;
    };
    std::vector<LineVariant> v;
    if (!h.zip.empty()) {
        v = look_in(h.zip);
    } else {
        std::error_code ec;
        const fs::path file = feed_file(*h.feed, cache);
        if (fs::exists(file, ec)) v = look_in(file);
        const auto size = fs::file_size(file, ec);
        if (v.empty() && !s->stop && (ec || size != h.size)) { // not here, or an older one than the index's
            fs::create_directories(cache, ec);
            const auto room = fs::space(cache, ec);
            if (!ec && room.available < h.size + (200ull << 20)) {
                char b[320];
                std::snprintf(b, sizeof(b), tr_lit("No hay lugar en el disco: ese archivo ocupa %d MB"), static_cast<int>(h.size >> 20));
                say({}, b);
                return {};
            }
            say(tr_lit("bajando el archivo de su empresa"), {});
            std::string e;
            if (!fetch_feed(*h.feed, file, e, s->bytes, s->stop)) {
                say({}, e);
                return {};
            }
            v = look_in(file);
        }
    }
    if (v.empty() && !s->stop) { // (its file names it and leaves out where it stops, as Istanbul's with 650 of its 800 lines: volunteers may have it)
        CityHit c = where_of(h.zip.empty() ? feed_file(*h.feed, cache) : h.zip);
        if (c.n > c.s && c.n - c.s < 1.5 && c.e - c.w < 2.2) { // (not a whole country's: there is one of that number in every town)
            say(tr_lit("Miro si al menos figura en OpenStreetMap..."), {});
            c.name = h.line.zone, c.cc = cc;
            std::string e;
            v = search_lines(c, h.line.ref, e);
            std::erase_if(v, [&](const LineVariant& x) { return line_rank(x, h.line.ref) > 0; });
            for (auto& x : v) x.place = h.line.zone, x.cc = cc;
        }
    }
    say({}, v.empty() ? std::string(tr_lit("Esa línea ya no está en el archivo de su empresa")) : std::string());
    return v;
}

std::string home_country() {
    wchar_t w[8]{};
    const int n = GetGeoInfoW(GetUserGeoID(GEOCLASS_NATION), GEO_ISO2, w, 8, 0);
    if (n != 3 && GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT, LOCALE_SISO3166CTRYNAME, w, 8) != 3) return {};
    std::string cc;
    for (int i = 0; i < 2; ++i) cc += static_cast<char>(w[i]);
    const auto& all = country_codes();
    return std::find(all.begin(), all.end(), cc) == all.end() ? std::string() : cc;
}
