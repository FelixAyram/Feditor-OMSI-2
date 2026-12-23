#include "routegen/osm_data.hpp"

#include "../../third_party/miniz/miniz.h"
#include "omsi/http_client.hpp"
#include "omsi/logger.hpp"
#include "ui/i18n.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <map>
#include <mutex>
#include <set>
#include <thread>

namespace omsi::routegen {

namespace fs = std::filesystem;
using omsi::ui::i18n::tr_lit;

const std::string& tag(const Tags& t, const char* k) {
    static const std::string none;
    for (const auto& [a, b] : t)
        if (a == k) return b;
    return none;
}

namespace {

// ---- a small JSON reader: walks the "elements" array and fills OsmData as it goes (no tree in memory) ----
struct Reader {
    const char* p;
    const char* e;
    bool bad = false;
    void ws() {
        while (p < e && (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t')) ++p;
    }
    bool eat(char c) {
        ws();
        if (p < e && *p == c) {
            ++p;
            return true;
        }
        return false;
    }
    std::string str() {
        std::string o;
        ws();
        if (p >= e || *p != '"') {
            bad = true;
            return o;
        }
        ++p;
        while (p < e && *p != '"') {
            if (*p == '\\' && p + 1 < e) {
                ++p;
                switch (*p) {
                case 'n': o += '\n'; break;
                case 't': o += '\t'; break;
                case 'r': o += '\r'; break;
                case 'b': case 'f': break;
                case 'u': {
                    if (e - p < 5) {
                        bad = true;
                        return o;
                    }
                    unsigned c = static_cast<unsigned>(std::strtoul(std::string(p + 1, 4).c_str(), nullptr, 16));
                    p += 4;
                    if (c >= 0xD800 && c < 0xDC00 && e - p > 6 && p[1] == '\\' && p[2] == 'u') {
                        const unsigned lo = static_cast<unsigned>(std::strtoul(std::string(p + 3, 4).c_str(), nullptr, 16));
                        c = 0x10000 + ((c - 0xD800) << 10) + (lo - 0xDC00);
                        p += 6;
                    }
                    if (c < 0x80) o += static_cast<char>(c);
                    else if (c < 0x800) o += static_cast<char>(0xC0 | (c >> 6)), o += static_cast<char>(0x80 | (c & 63));
                    else if (c < 0x10000)
                        o += static_cast<char>(0xE0 | (c >> 12)), o += static_cast<char>(0x80 | ((c >> 6) & 63)),
                            o += static_cast<char>(0x80 | (c & 63));
                    else
                        o += static_cast<char>(0xF0 | (c >> 18)), o += static_cast<char>(0x80 | ((c >> 12) & 63)),
                            o += static_cast<char>(0x80 | ((c >> 6) & 63)), o += static_cast<char>(0x80 | (c & 63));
                    break;
                }
                default: o += *p;
                }
                ++p;
            } else {
                o += *p++;
            }
        }
        if (p < e) ++p;
        else bad = true;
        return o;
    }
    double num() {
        ws();
        char* q = nullptr;
        const double v = std::strtod(p, &q);
        if (q == p) bad = true;
        else p = q;
        return v;
    }
    std::int64_t inum() {
        ws();
        char* q = nullptr;
        const long long v = std::strtoll(p, &q, 10);
        if (q == p) bad = true;
        else p = q;
        return v;
    }
    void skip() {
        ws();
        if (p >= e) {
            bad = true;
            return;
        }
        if (*p == '"') {
            (void)str();
        } else if (*p == '{' || *p == '[') {
            const char close = *p == '{' ? '}' : ']';
            const bool obj = *p == '{';
            ++p;
            if (eat(close)) return;
            while (!bad) {
                if (obj) {
                    (void)str();
                    if (!eat(':')) bad = true;
                }
                skip();
                if (eat(',')) continue;
                if (!eat(close)) bad = true;
                break;
            }
        } else {
            while (p < e && *p != ',' && *p != '}' && *p != ']') ++p;
        }
    }
    template <class F> void object(F&& f) {
        if (!eat('{')) {
            bad = true;
            return;
        }
        if (eat('}')) return;
        while (!bad) {
            const std::string k = str();
            if (!eat(':')) {
                bad = true;
                return;
            }
            f(k);
            if (eat(',')) continue;
            if (!eat('}')) bad = true;
            return;
        }
    }
    template <class F> void array(F&& f) {
        if (!eat('[')) {
            bad = true;
            return;
        }
        if (eat(']')) return;
        while (!bad) {
            f();
            if (eat(',')) continue;
            if (!eat(']')) bad = true;
            return;
        }
    }
};

std::wstring widen(const std::string& s) { return std::wstring(s.begin(), s.end()); } // (ASCII only: URLs)

std::string url_escape(const std::string& s) {
    std::string o;
    for (unsigned char c : s) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') o += static_cast<char>(c);
        else {
            char b[4];
            std::snprintf(b, sizeof(b), "%%%02X", c);
            o += b;
        }
    }
    return o;
}

constexpr const wchar_t* kUa = L"User-Agent: Feditor (OMSI map editor)\r\n";

bool pause(int ms, const Job* job) {
    for (int t = 0; t < ms; t += 100) {
        if (job && job->cancelled()) return false;
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    return !(job && job->cancelled());
}

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

} // namespace

bool parse_osm_json(const std::string& text, OsmData& d) {
    Reader r{text.data(), text.data() + text.size()};
    bool any = false;
    r.object([&](const std::string& key) {
        if (key != "elements") return r.skip();
        any = true;
        r.array([&] {
            std::string type;
            std::int64_t id = 0;
            ONode n;
            OWay w;
            ORelation rel;
            Tags tags;
            r.object([&](const std::string& k) {
                if (k == "type") type = r.str();
                else if (k == "id") id = r.inum();
                else if (k == "lat") n.lat = r.num();
                else if (k == "lon") n.lon = r.num();
                else if (k == "nodes") r.array([&] { w.nodes.push_back(r.inum()); });
                else if (k == "tags") r.object([&](const std::string& tk) { tags.emplace_back(tk, r.str()); });
                else if (k == "members")
                    r.array([&] {
                        OMember m;
                        r.object([&](const std::string& mk) {
                            if (mk == "type") {
                                const auto t = r.str();
                                m.type = t.empty() ? 'w' : t[0];
                            } else if (mk == "ref") m.ref = r.inum();
                            else if (mk == "role") m.role = r.str();
                            else r.skip();
                        });
                        rel.members.push_back(std::move(m));
                    });
                else r.skip();
            });
            if (r.bad) return;
            if (type == "node") {
                auto& o = d.nodes[id];
                o.lat = n.lat;
                o.lon = n.lon;
                if (!tags.empty()) o.tags = std::move(tags); // (the skeleton copy of a node has none)
            } else if (type == "way") {
                auto& o = d.ways[id];
                o.id = id;
                if (!w.nodes.empty()) o.nodes = std::move(w.nodes);
                if (!tags.empty()) o.tags = std::move(tags);
            } else if (type == "relation") {
                auto& o = d.rels[id];
                o.id = id;
                if (!rel.members.empty()) o.members = std::move(rel.members);
                if (!tags.empty()) o.tags = std::move(tags);
            }
        });
    });
    return any && !r.bad;
}

std::string overpass(const std::string& query, std::string& err, const Job* job, int rounds) {
    static const char* kHosts[] = {"https://overpass-api.de/api/interpreter",
                                   "https://overpass.kumi.systems/api/interpreter",
                                   "https://overpass.private.coffee/api/interpreter",
                                   "https://maps.mail.ru/osm/tools/overpass/api/interpreter"};
    // each server's state: queries under way, and until when it is left alone after refusing one
    static std::mutex s_mu;
    static int s_busy[4]{};
    static std::chrono::steady_clock::time_point s_rest[4]{};
    static int s_good = 0; // (the one that answered last goes first)
    using clk = std::chrono::steady_clock;
    const std::string body = "data=" + url_escape(query);
    int wait = 1500;
    for (int round = 0; round < rounds; ++round) {
        bool tried[4]{};
        for (int k = 0; k < 4; ++k) {
            if (job && job->cancelled()) return {};
            int h = -1;
            {
                std::lock_guard<std::mutex> lk(s_mu);
                double best = 1e18;
                for (int i = 0; i < 4; ++i) {
                    if (tried[i]) continue;
                    const double rest = std::chrono::duration<double>(s_rest[i] - clk::now()).count();
                    const double cost = (std::max)(0.0, rest) * 10.0 + s_busy[i] * 4.0 + (i == s_good ? 0 : 1) + ((i - s_good + 4) % 4) * 0.1;
                    if (cost < best) best = cost, h = i;
                }
                tried[h] = true;
                ++s_busy[h];
            }
            const auto resp = http::http_post(widen(kHosts[h]), body,
                                              std::wstring(L"Content-Type: application/x-www-form-urlencoded\r\n") + kUa);
            std::string t(resp.body.begin(), resp.body.end());
            if (resp.status == 200 && !t.empty() && t[0] == '{' && t.find("\"elements\"") != std::string::npos &&
                t.find("runtime error") == std::string::npos) {
                std::lock_guard<std::mutex> lk(s_mu);
                --s_busy[h];
                s_good = h;
                s_rest[h] = {};
                return t;
            }
            {
                std::lock_guard<std::mutex> lk(s_mu);
                --s_busy[h];
                s_rest[h] = clk::now() + std::chrono::seconds(resp.status == 429 ? 25 : 60);
            }
            err = std::string(tr_lit("Los servidores de OpenStreetMap no responden")) + " (" +
                  (resp.status ? std::to_string(resp.status) : resp.error) + ")";
            log::info(std::string("overpass ") + kHosts[h] + " -> " + std::to_string(resp.status) + " " + resp.error);
        }
        if (round + 1 < rounds && !pause(wait, job)) return {};
        wait *= 2;
    }
    return {};
}

bool fetch_relation(std::int64_t id, OsmData& d, std::string& err, const Job* job) {
    for (int k = 0; k < 3; ++k) {
        if (job && job->cancelled()) return false;
        const auto resp =
            http::http_get(widen("https://api.openstreetmap.org/api/0.6/relation/" + std::to_string(id) + "/full.json"), kUa);
        if (resp.status == 200) {
            const std::string t(resp.body.begin(), resp.body.end());
            if (parse_osm_json(t, d) && d.rels.count(id)) return true;
        }
        if (resp.status == 404 || resp.status == 410) {
            err = tr_lit("Ese recorrido no existe en OpenStreetMap");
            return false;
        }
        if (!pause(1200 * (k + 1), job)) return false;
    }
    const auto t = overpass("[out:json][timeout:90];relation(" + std::to_string(id) + ");out body;>;out body qt;", err, job);
    return !t.empty() && parse_osm_json(t, d) && d.rels.count(id);
}

namespace {
void merge(OsmData& to, OsmData&& from) {
    for (auto& [id, n] : from.nodes) {
        auto& o = to.nodes[id];
        o.lat = n.lat;
        o.lon = n.lon;
        if (!n.tags.empty()) o.tags = std::move(n.tags);
    }
    for (auto& [id, w] : from.ways) {
        auto& o = to.ways[id];
        o.id = id;
        if (!w.nodes.empty()) o.nodes = std::move(w.nodes);
        if (!w.tags.empty()) o.tags = std::move(w.tags);
    }
    for (auto& [id, r] : from.rels) {
        auto& o = to.rels[id];
        o.id = id;
        if (!r.members.empty()) o.members = std::move(r.members);
        if (!r.tags.empty()) o.tags = std::move(r.tags);
    }
}
} // namespace

bool fetch_features(const std::vector<Box>& boxes, OsmData& all, const fs::path& cache, std::string& all_err, Job& job,
                    const std::function<void(int, int)>& progress) {
    std::error_code ec;
    if (!cache.empty()) fs::create_directories(cache, ec);
    // a handful of boxes per query: one per tile was too many requests, all in one timed out on long lines
    constexpr std::size_t kPer = 6;
    const std::size_t total = (boxes.size() + kPer - 1) / kPer;
    std::mutex mu;
    int finished = 0;
    auto one = [&](std::size_t g) -> bool {
        if (job.cancelled()) return false;
        std::error_code ec;
        std::string err;
        OsmData d;
        std::string body;
        std::string key;
        for (std::size_t i = g * kPer; i < (std::min)(boxes.size(), (g + 1) * kPer); ++i) {
            const auto& b = boxes[i];
            char bb[128];
            std::snprintf(bb, sizeof(bb), "(%.5f,%.5f,%.5f,%.5f)", b.s, b.w, b.n, b.e);
            key += bb;
            const std::string x = bb;
            body += "way[highway]" + x + ";way[building]" + x + ";way[natural~\"^(wood|water|tree_row|scrub)$\"]" + x +
                    ";way[landuse~\"^(grass|forest|recreation_ground|village_green|residential|farmland|meadow|cemetery)$\"]" + x +
                    ";way[leisure~\"^(park|garden|pitch|playground|schoolyard)$\"]" + x + ";node[natural=tree]" + x +
                    ";way[amenity~\"^(parking|school|grave_yard)$\"]" + x + ";way[place=square]" + x +
                    ";node[amenity~\"^(bench|waste_basket|fountain)$\"]" + x + ";node[historic~\"^(monument|memorial)$\"]" + x +
                    // (not the water: a river's is the whole river)
                    ";rel[type=multipolygon][leisure~\"^(park|garden|pitch|playground)$\"]" + x +
                    ";rel[type=multipolygon][landuse~\"^(cemetery|recreation_ground|village_green)$\"]" + x +
                    ";rel[type=multipolygon][place=square]" + x + ";rel[type=multipolygon][amenity~\"^(parking|school|grave_yard)$\"]" + x +
                    ";way[railway~\"^(rail|light_rail)$\"]" + x + ";node[crossing=traffic_signals]" + x +
                    ";node[highway~\"^(traffic_signals|bus_stop|street_lamp|stop|give_way)$\"]" + x + ";";
        }
        const std::size_t hash = std::hash<std::string>{}(key + "v6");
        char fn[64];
        std::snprintf(fn, sizeof(fn), "osm_%016zx.json", hash);
        const fs::path file = cache.empty() ? fs::path{} : cache / fn;
        std::string t;
        if (!file.empty() && fs::exists(file, ec)) {
            std::ifstream in(file, std::ios::binary);
            t.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
            if (!parse_osm_json(t, d)) t.clear();
        }
        if (t.empty()) {
            t = overpass("[out:json][timeout:120];(" + body + ")->.a;.a out body;.a >;out skel qt;way.a[highway]->.w;"
                         "(rel(bw.w)[type=route][route~\"^(bus|trolleybus|minibus)$\"];rel(bw.w)[type=restriction];);out body;", // (the lines on those streets, without their ways; the turns not allowed)
                         err, &job, 3);
            if (!t.empty() && parse_osm_json(t, d)) {
                if (!file.empty()) std::ofstream(file, std::ios::binary) << t;
            } else {
                // the query servers are down: the same area from OpenStreetMap itself, a box at a time
                t.clear();
                for (std::size_t i = g * kPer; i < (std::min)(boxes.size(), (g + 1) * kPer); ++i) {
                    const auto& b = boxes[i];
                    char u[256];
                    std::snprintf(u, sizeof(u), "https://api.openstreetmap.org/api/0.6/map.json?bbox=%.5f,%.5f,%.5f,%.5f", b.w,
                                  b.s, b.e, b.n);
                    char fb[64];
                    std::snprintf(fb, sizeof(fb), "box_%016zx.json", std::hash<std::string>{}(u));
                    const fs::path bf = cache.empty() ? fs::path{} : cache / fb;
                    std::string bt;
                    if (!bf.empty() && fs::exists(bf, ec)) {
                        std::ifstream in(bf, std::ios::binary);
                        bt.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
                    } else {
                        for (int k = 0; k < 3 && bt.empty(); ++k) {
                            const auto resp = http::http_get(widen(u), kUa);
                            if (resp.status == 200) bt.assign(resp.body.begin(), resp.body.end());
                            else if (!pause(2000 * (k + 1), &job)) return false;
                        }
                        if (!bt.empty() && !bf.empty()) std::ofstream(bf, std::ios::binary) << bt;
                    }
                    if (bt.empty() || !parse_osm_json(bt, d)) {
                        std::lock_guard<std::mutex> lk(mu);
                        all_err = err;
                        return false;
                    }
                    if (job.cancelled()) return false;
                }
                err.clear();
            }
        }
        std::lock_guard<std::mutex> lk(mu);
        merge(all, std::move(d));
        if (progress) progress(++finished, static_cast<int>(total));
        return true;
    };
    // (three at a time: what the public servers put up with from one visitor)
    std::atomic<std::size_t> next{0};
    std::atomic<bool> good{true};
    std::vector<std::thread> th;
    for (std::size_t t = 0; t < (std::min)(total, static_cast<std::size_t>(3)); ++t)
        th.emplace_back([&] {
            for (std::size_t g; good && (g = next++) < total;) {
                try {
                    if (!one(g)) good = false;
                } catch (const std::exception&) {
                    good = false;
                }
            }
        });
    for (auto& t : th) t.join();
    return good;
}

std::vector<LineVariant> search_lines(const std::string& city, const std::string& line, std::string& err) {
    std::vector<LineVariant> out;
    err.clear();
    auto from_rel = [](const ORelation& r) {
        LineVariant v;
        v.osm_id = r.id;
        v.ref = tag(r.tags, "ref");
        v.name = tag(r.tags, "name");
        v.from = tag(r.tags, "from");
        v.to = tag(r.tags, "to");
        v.op = tag(r.tags, "operator");
        v.network = tag(r.tags, "network");
        return v;
    };
    // a relation link or number
    for (const auto* s : {&city, &line}) {
        const auto at = s->find("relation/");
        std::int64_t id = 0;
        if (at != std::string::npos) id = std::strtoll(s->c_str() + at + 9, nullptr, 10);
        else if (s->size() >= 6 && std::all_of(s->begin(), s->end(), [](unsigned char c) { return std::isdigit(c); }))
            id = std::strtoll(s->c_str(), nullptr, 10);
        if (id <= 0) continue;
        OsmData d;
        if (!fetch_relation(id, d, err, nullptr)) return out;
        const auto& r = d.rels.at(id);
        if (tag(r.tags, "type") == "route_master") {
            std::string q = "[out:json][timeout:40];relation(id:";
            for (std::size_t i = 0; i < r.members.size(); ++i) q += (i ? "," : "") + std::to_string(r.members[i].ref);
            const auto t = overpass(q + ");out tags;", err, nullptr);
            OsmData m;
            if (!t.empty()) parse_osm_json(t, m);
            for (const auto& [k, x] : m.rels) out.push_back(from_rel(x));
        } else {
            out.push_back(from_rel(r));
        }
        return out;
    }
    if (city.empty() || line.empty()) {
        err = tr_lit("Poné la ciudad y la línea");
        return out;
    }
    // where is the city (Nominatim: one request per search, as its rules ask)
    const auto g = http::http_get(
        widen("https://nominatim.openstreetmap.org/search?format=json&limit=1&q=" + url_escape(city)), kUa);
    const std::string gt(g.body.begin(), g.body.end());
    double bb[4] = {0, 0, 0, 0};
    const auto b = gt.find("\"boundingbox\":[");
    if (g.status != 200 || b == std::string::npos) {
        err = g.status == 200 ? tr_lit("No encuentro esa ciudad") : tr_lit("No se pudo buscar la ciudad (sin conexión?)");
        return out;
    }
    {
        const char* p = gt.c_str() + b + 15;
        for (double& v : bb) {
            while (*p && *p != '"') ++p;
            if (*p) ++p;
            v = std::strtod(p, nullptr);
            while (*p && *p != '"') ++p;
            if (*p) ++p;
        }
    }
    // (a province or a country is too large to look through: its middle ~60 km)
    const double cla = (bb[0] + bb[1]) * 0.5, clo = (bb[2] + bb[3]) * 0.5;
    const double hla = (std::clamp)((bb[1] - bb[0]) * 0.5, 0.04, 0.30), hlo = (std::clamp)((bb[3] - bb[2]) * 0.5, 0.05, 0.38);
    std::string re;
    for (char c : line) {
        if (std::strchr(".^$|()[]{}*+?\\\"", c)) {
            if (c != '"') re += std::string("\\\\") + c;
        } else re += c;
    }
    char q[768];
    std::snprintf(q, sizeof(q),
                  "[out:json][timeout:40];relation[type=route][route~\"^(bus|trolleybus|minibus)$\"][ref~\"^(L[ií]nea )?%s([ -]?[A-Z]?)([ (/-].*)?$\",i]"
                  "(%.4f,%.4f,%.4f,%.4f);out tags;",
                  re.c_str(), cla - hla, clo - hlo, cla + hla, clo + hlo);
    const auto t = overpass(q, err, nullptr, 3);
    if (t.empty()) return out;
    OsmData d;
    if (!parse_osm_json(t, d)) {
        err = tr_lit("Respuesta ilegible de OpenStreetMap");
        return out;
    }
    err.clear();
    for (const auto& [id, r] : d.rels) out.push_back(from_rel(r));
    std::sort(out.begin(), out.end(), [](const LineVariant& a, const LineVariant& c) {
        return std::tie(a.ref, a.name, a.osm_id) < std::tie(c.ref, c.name, c.osm_id);
    });
    if (out.empty()) err = tr_lit("OpenStreetMap no tiene esa línea ahí; probá con un archivo GTFS de la ciudad");
    return out;
}

// ---- GTFS (.zip of .txt tables) ----
namespace {

std::vector<std::string> csv_row(const char*& p, const char* e) {
    std::vector<std::string> out(1);
    bool q = false;
    while (p < e) {
        const char c = *p++;
        if (q) {
            if (c == '"') {
                if (p < e && *p == '"') out.back() += '"', ++p;
                else q = false;
            } else out.back() += c;
        } else if (c == '"') q = true;
        else if (c == ',') out.emplace_back();
        else if (c == '\n') break;
        else if (c != '\r') out.back() += c;
    }
    return out;
}

struct Zip {
    mz_zip_archive z{};
    bool ok = false;
    std::string raw;
    explicit Zip(const fs::path& p) {
        FILE* f = nullptr;
#ifdef _WIN32
        _wfopen_s(&f, p.c_str(), L"rb");
#else
        f = std::fopen(p.string().c_str(), "rb");
#endif
        if (!f) return;
        file = f;
        ok = mz_zip_reader_init_cfile(&z, f, 0, 0) != 0;
    }
    ~Zip() {
        if (ok) mz_zip_reader_end(&z);
        if (file) std::fclose(file);
    }
    FILE* file = nullptr;
    // rows of a table through a callback: columns by name (missing = "")
    bool table(const char* name, const std::vector<std::string>& cols,
               const std::function<bool(const std::vector<std::string>&)>& f) {
        int idx = -1;
        for (mz_uint i = 0; i < mz_zip_reader_get_num_files(&z); ++i) {
            char fn[512];
            mz_zip_reader_get_filename(&z, i, fn, sizeof(fn));
            const std::string s = lower(fn);
            if (s == name || (s.size() > std::strlen(name) && s.compare(s.size() - std::strlen(name) - 1, std::string::npos,
                                                                          std::string("/") + name) == 0))
                idx = static_cast<int>(i);
        }
        if (idx < 0) return false;
        // read as it unpacks: a city's stop_times.txt has more than a gigabyte
        auto* it = mz_zip_reader_extract_iter_new(&z, static_cast<mz_uint>(idx), 0);
        if (!it) return false;
        std::string buf;
        std::vector<int> want; // the table's column -> the wanted one
        std::vector<std::string> v(cols.size());
        bool first = true, more = true, go = true;
        std::size_t at = 0;
        while (go) {
            // up to the last whole line there is
            std::size_t end = more ? std::string::npos : buf.size();
            if (more) {
                buf.erase(0, at);
                at = 0;
                const std::size_t had = buf.size();
                buf.resize(had + (1u << 20));
                const std::size_t got = mz_zip_reader_extract_iter_read(it, buf.data() + had, 1u << 20);
                buf.resize(had + got);
                more = got > 0;
                if (first && buf.size() >= 3 && std::memcmp(buf.data(), "\xEF\xBB\xBF", 3) == 0) at = 3;
                bool q = false;
                for (std::size_t i = at; i < buf.size(); ++i) {
                    if (buf[i] == '"') q = !q;
                    else if (buf[i] == '\n' && !q) end = i + 1;
                }
                if (!more) end = buf.size();
                if (end == std::string::npos) continue;
            }
            const char *p = buf.data() + at, *e = buf.data() + end;
            if (first && p < e) {
                first = false;
                for (auto h : csv_row(p, e)) {
                    while (!h.empty() && h.back() == ' ') h.pop_back();
                    const auto k = std::find(cols.begin(), cols.end(), h);
                    want.push_back(k == cols.end() ? -1 : static_cast<int>(k - cols.begin()));
                }
            }
            while (p < e && go) {
                for (auto& s : v) s.clear();
                std::size_t c = 0;
                bool q = false;
                for (; p < e; ++p) {
                    const char ch = *p;
                    std::string* to = c < want.size() && want[c] >= 0 ? &v[static_cast<std::size_t>(want[c])] : nullptr;
                    if (q) {
                        if (ch != '"') {
                            if (to) *to += ch;
                        } else if (p + 1 < e && p[1] == '"') {
                            if (to) *to += '"';
                            ++p;
                        } else {
                            q = false;
                        }
                    } else if (ch == '"') q = true;
                    else if (ch == ',') ++c;
                    else if (ch == '\n') break;
                    else if (ch != '\r' && to) *to += ch;
                }
                if (p < e) ++p;
                go = f(v);
            }
            at = end;
            if (!more) break;
        }
        mz_zip_reader_extract_iter_free(it);
        return true;
    }
};

} // namespace

std::vector<Feed> find_feeds(const std::string& city, const fs::path& cache, std::string& err) {
    std::vector<Feed> out;
    err.clear();
    const auto g = http::http_get(widen("https://nominatim.openstreetmap.org/search?format=json&addressdetails=1&limit=1&q=" + url_escape(city)), kUa);
    const std::string gt(g.body.begin(), g.body.end());
    std::string cc;
    if (const auto i = gt.find("\"country_code\":\""); i != std::string::npos) cc = gt.substr(i + 16, 2);
    for (auto& ch : cc) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
    auto num = [&](const char* k) {
        const auto at = gt.find(k);
        return at == std::string::npos ? 1e9 : std::strtod(gt.c_str() + at + std::strlen(k), nullptr);
    };
    const double la = num("\"lat\":\""), lo = num("\"lon\":\"");
    if (g.status != 200 || la > 1e8 || lo > 1e8) {
        err = g.status == 200 ? tr_lit("No encuentro esa ciudad") : tr_lit("No se pudo buscar la ciudad (sin conexión?)");
        return out;
    }
    std::error_code ec;
    fs::create_directories(cache, ec);
    const fs::path file = cache / "feeds_v2.csv";
    const auto age = fs::exists(file, ec) ? fs::file_time_type::clock::now() - fs::last_write_time(file, ec) : fs::file_time_type::duration::max();
    if (age > std::chrono::hours(24 * 14)) (void)http::http_get_file(L"https://files.mobilitydatabase.org/feeds_v2.csv", file);
    std::ifstream in(file, std::ios::binary);
    const std::string t((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (t.empty()) {
        err = tr_lit("No se pudo bajar el catálogo de transporte (sin conexión?)");
        return out;
    }
    const char *p = t.data(), *e = p + t.size();
    const auto head = csv_row(p, e);
    auto col = [&](const char* n) {
        const auto it = std::find(head.begin(), head.end(), n);
        return static_cast<std::size_t>(it - head.begin());
    };
    const std::size_t c_id = col("id"), c_type = col("data_type"), c_cc = col("location.country_code"), c_sub = col("location.subdivision_name"),
                      c_mun = col("location.municipality"), c_prov = col("provider"), c_name = col("name"), c_direct = col("urls.direct_download"),
                      c_auth = col("urls.authentication_type"), c_latest = col("urls.latest"), c_lic = col("urls.license"),
                      c_s = col("location.bounding_box.minimum_latitude"), c_n = col("location.bounding_box.maximum_latitude"),
                      c_w = col("location.bounding_box.minimum_longitude"), c_e = col("location.bounding_box.maximum_longitude"), c_st = col("status");
    while (p < e) {
        const auto r = csv_row(p, e);
        auto at = [&](std::size_t i) { return i < r.size() ? r[i] : std::string(); };
        if (at(c_type) != "gtfs" || at(c_st) == "deprecated" || at(c_s).empty()) continue;
        const double s = std::strtod(at(c_s).c_str(), nullptr), n = std::strtod(at(c_n).c_str(), nullptr), w = std::strtod(at(c_w).c_str(), nullptr),
                     o = std::strtod(at(c_e).c_str(), nullptr);
        if (la < s || la > n || lo < w || lo > o) continue;
        // (a stray stop at 0, 0 makes a small town's box span half the world: a big one only counts in its own country)
        if ((n - s) * (o - w) > 60.0 && !cc.empty() && at(c_cc) != cc) continue;
        Feed f;
        f.id = at(c_id);
        f.provider = at(c_prov) + (at(c_name).empty() ? "" : " (" + at(c_name) + ")");
        for (const auto i : {c_mun, c_sub, c_cc})
            if (!at(i).empty()) f.place += (f.place.empty() ? "" : ", ") + at(i);
        const auto auth = at(c_auth);
        f.url = !at(c_latest).empty() ? at(c_latest) : auth.empty() || auth == "0" ? at(c_direct) : std::string();
        f.license = at(c_lic);
        f.old = at(c_st) == "inactive";
        f.area = (n - s) * (o - w);
        if (!f.url.empty()) out.push_back(std::move(f));
    }
    std::sort(out.begin(), out.end(), [](const Feed& a, const Feed& b) { return std::tie(a.area, a.id) < std::tie(b.area, b.id); });
    if (out.size() > 80) out.resize(80);
    if (out.empty()) err = tr_lit("Ninguna empresa de esa ciudad publica sus recorridos: probá con OpenStreetMap");
    return out;
}

fs::path download_feed(const Feed& f, const fs::path& cache, std::string& err, std::atomic<std::uint64_t>& progress, const std::atomic<bool>& stop) {
    std::error_code ec;
    fs::create_directories(cache, ec);
    std::string n;
    for (const char c : f.id) n += std::isalnum(static_cast<unsigned char>(c)) ? c : '_';
    const fs::path file = cache / ("gtfs_" + n + ".zip");
    if (fs::exists(file, ec)) return file;
    const auto r = http::http_get_file(widen(f.url), file, [&](std::uint64_t got, std::uint64_t) {
        progress = got;
        return !stop;
    });
    if (fs::exists(file, ec)) return file;
    err = std::string(tr_lit("No se pudo bajar ese archivo")) + " (" + (r.error.empty() ? std::to_string(r.status) : r.error) + ")";
    return {};
}

std::vector<LineVariant> search_gtfs(const fs::path& zip, const std::string& line, std::string& err) {
    std::vector<LineVariant> out;
    err.clear();
    Zip z(zip);
    if (!z.ok) {
        err = tr_lit("No se pudo abrir el archivo GTFS (.zip)");
        return out;
    }
    struct Route {
        std::string shorty, longy;
    };
    std::map<std::string, Route> routes;
    const std::string want = lower(line);
    const bool has = z.table("routes.txt", {"route_id", "route_short_name", "route_long_name", "route_type"}, [&](const auto& r) {
        if (!r[3].empty()) {
            const int t = std::atoi(r[3].c_str());
            if (!(t == 3 || t == 11 || (t >= 700 && t < 800))) return true; // buses
        }
        const auto s = lower(r[1]);
        const bool m = want.empty() || s == want ||
                       (s.size() > want.size() && s.compare(0, want.size(), want) == 0 &&
                        !std::isdigit(static_cast<unsigned char>(s[want.size()])));
        if (m) routes[r[0]] = {r[1], r[2]};
        return true;
    });
    if (!has) {
        err = tr_lit("Ese .zip no es un GTFS (falta routes.txt)");
        return out;
    }
    // one trip per route, direction and shape: the most used shape first
    struct Pick {
        std::string trip, head;
        int n = 0;
    };
    std::map<std::tuple<std::string, std::string, std::string>, Pick> picks;
    z.table("trips.txt", {"route_id", "trip_id", "trip_headsign", "direction_id", "shape_id"}, [&](const auto& r) {
        if (!routes.count(r[0])) return true;
        auto& p = picks[{r[0], r[3], r[4].empty() ? r[2] : r[4]}];
        if (p.n++ == 0) p.trip = r[1], p.head = r[2];
        return true;
    });
    std::map<std::pair<std::string, std::string>, const Pick*> best;
    std::map<std::pair<std::string, std::string>, std::string> best_route;
    for (const auto& [k, p] : picks) {
        auto& b = best[{std::get<0>(k), std::get<1>(k)}];
        if (!b || p.n > b->n) b = &p;
    }
    for (const auto& [k, p] : best) {
        LineVariant v;
        const auto& r = routes[k.first];
        v.ref = r.shorty.empty() ? r.longy : r.shorty;
        v.name = r.shorty.empty() ? p->head : r.shorty + (p->head.empty() ? (r.longy.empty() ? "" : ": " + r.longy) : " -> " + p->head);
        v.to = p->head;
        v.gtfs_shape = p->trip;
        out.push_back(std::move(v));
        if (out.size() >= 400) break;
    }
    if (out.empty()) err = tr_lit("Ese GTFS no tiene esa línea");
    return out;
}

std::vector<GtfsNear> gtfs_near(const fs::path& zip, const std::function<bool(double, double)>& here, double least) {
    std::vector<GtfsNear> out;
    Zip z(zip);
    if (!z.ok) return out;
    std::map<std::string, std::pair<std::string, std::string>> lines; // route -> its number and name
    z.table("routes.txt", {"route_id", "route_short_name", "route_long_name", "route_type"}, [&](const auto& r) {
        const int t = r[3].empty() ? 3 : std::atoi(r[3].c_str());
        if (t == 3 || t == 11 || (t >= 700 && t < 800)) lines[r[0]] = {r[1].empty() ? r[2] : r[1], r[2]};
        return true;
    });
    std::map<std::tuple<std::string, std::string, std::string>, std::pair<int, std::string>> used; // route, direction, shape
    z.table("trips.txt", {"route_id", "trip_headsign", "direction_id", "shape_id"}, [&](const auto& r) {
        if (r[3].empty() || !lines.count(r[0])) return true;
        auto& u = used[{r[0], r[2], r[3]}];
        if (u.first++ == 0) u.second = r[1];
        return true;
    });
    std::map<std::pair<std::string, std::string>, std::pair<int, std::string>> best; // route, direction -> its usual shape
    for (const auto& [k, u] : used) {
        auto& b = best[{std::get<0>(k), std::get<1>(k)}];
        if (u.first > b.first) b = {u.first, std::get<2>(k)};
    }
    std::map<std::string, std::vector<std::tuple<int, double, double>>> pts;
    for (const auto& [k, b] : best) pts[b.second];
    z.table("shapes.txt", {"shape_id", "shape_pt_lat", "shape_pt_lon", "shape_pt_sequence"}, [&](const auto& r) {
        if (const auto i = pts.find(r[0]); i != pts.end())
            i->second.emplace_back(std::atoi(r[3].c_str()), std::strtod(r[1].c_str(), nullptr), std::strtod(r[2].c_str(), nullptr));
        return true;
    });
    for (const auto& [k, b] : best) {
        auto& p = pts[b.second];
        std::sort(p.begin(), p.end());
        std::vector<std::pair<double, double>> run;
        double l = 0;
        const auto end = [&] {
            if (l >= least) {
                GtfsNear n;
                n.metres = l;
                n.shape = run;
                n.ref = lines[k.first].first;
                n.to = used[{k.first, k.second, b.second}].second;
                n.name = n.ref + (n.to.empty() ? "" : " -> " + n.to);
                out.push_back(std::move(n));
            }
            run.clear();
            l = 0;
        };
        for (const auto& [q, la, lo] : p) {
            if (!here(la, lo)) {
                end();
                continue;
            }
            if (!run.empty()) l += std::hypot((la - run.back().first) * 111195.0, (lo - run.back().second) * 111195.0 * std::cos(la * 0.0174533));
            run.emplace_back(la, lo);
        }
        end();
    }
    std::sort(out.begin(), out.end(), [](const GtfsNear& a, const GtfsNear& b) { return a.metres > b.metres; });
    return out;
}

bool gtfs_trip(const fs::path& zip, const std::string& trip_id, GtfsTrip& out, std::string& err) {
    Zip z(zip);
    if (!z.ok) {
        err = tr_lit("No se pudo abrir el archivo GTFS (.zip)");
        return false;
    }
    std::string shape;
    z.table("trips.txt", {"trip_id", "shape_id"}, [&](const auto& r) {
        if (r[0] != trip_id) return true;
        shape = r[1];
        return false;
    });
    std::vector<std::pair<int, std::string>> seq;
    std::size_t since = 0; // (a trip's stops stand together: no need to read the other millions)
    z.table("stop_times.txt", {"trip_id", "stop_id", "stop_sequence"}, [&](const auto& r) {
        if (r[0] == trip_id) seq.emplace_back(std::atoi(r[2].c_str()), r[1]), since = 0;
        return seq.empty() || ++since < 200000;
    });
    std::sort(seq.begin(), seq.end());
    std::map<std::string, GtfsStop> stops;
    std::set<std::string> need;
    for (const auto& s : seq) need.insert(s.second);
    z.table("stops.txt", {"stop_id", "stop_name", "stop_lat", "stop_lon"}, [&](const auto& r) {
        if (need.count(r[0])) stops[r[0]] = {r[1], std::strtod(r[2].c_str(), nullptr), std::strtod(r[3].c_str(), nullptr)};
        return true;
    });
    for (const auto& s : seq)
        if (stops.count(s.second)) out.stops.push_back(stops[s.second]);
    if (!shape.empty()) {
        std::vector<std::pair<int, std::pair<double, double>>> pts;
        z.table("shapes.txt", {"shape_id", "shape_pt_lat", "shape_pt_lon", "shape_pt_sequence"}, [&](const auto& r) {
            if (r[0] == shape)
                pts.push_back({std::atoi(r[3].c_str()), {std::strtod(r[1].c_str(), nullptr), std::strtod(r[2].c_str(), nullptr)}});
            return true;
        });
        std::sort(pts.begin(), pts.end());
        for (const auto& p : pts) out.shape.push_back(p.second);
    }
    if (out.shape.size() < 2)
        for (const auto& s : out.stops) out.shape.emplace_back(s.lat, s.lon);
    if (out.shape.size() < 2) {
        err = tr_lit("El GTFS no trae el recorrido de esa línea");
        return false;
    }
    return true;
}

} // namespace omsi::routegen
