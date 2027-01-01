#include "omsi/utf8_win32.hpp"
#include "routegen/ai_source.hpp"

#include <windows.h>

#include <algorithm>
#include <cctype>
#include <fstream>
#include <iterator>

#include "omsi/game_text.hpp"
#include "omsi/logger.hpp"

namespace omsi::routegen {
namespace fs = std::filesystem;
namespace {

std::wstring wide(const std::string& s, UINT cp) {
    std::wstring w(static_cast<std::size_t>((std::max)(0, MultiByteToWideChar(cp, 0, s.data(), static_cast<int>(s.size()), nullptr, 0))), L'\0');
    if (!w.empty()) MultiByteToWideChar(cp, 0, s.data(), static_cast<int>(s.size()), w.data(), static_cast<int>(w.size()));
    return w;
}
std::string narrow(const std::wstring& w, UINT cp) {
    std::string s(static_cast<std::size_t>((std::max)(0, WideCharToMultiByte(cp, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr))), '\0');
    if (!s.empty()) WideCharToMultiByte(cp, 0, w.data(), static_cast<int>(w.size()), s.data(), static_cast<int>(s.size()), nullptr, nullptr);
    return s;
}
std::string trim(const std::string& s) {
    const auto a = s.find_first_not_of(" \t"), b = s.find_last_not_of(" \t");
    return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}
std::string low(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
std::vector<std::string> lines_of(const fs::path& f) { // (ANSI, or UTF-16 as some editors leave it)
    std::ifstream in(f, std::ios::binary);
    std::string t((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (t.size() > 1 && static_cast<unsigned char>(t[0]) == 0xFF && static_cast<unsigned char>(t[1]) == 0xFE) {
        std::wstring w((t.size() - 2) / 2, L'\0');
        std::copy_n(t.data() + 2, w.size() * 2, reinterpret_cast<char*>(w.data()));
        t = text::utf8_to_page(narrow(w, CP_UTF8), text::game_page());
    } else if (t.rfind("\xEF\xBB\xBF", 0) == 0) t = text::utf8_to_page(t.substr(3), text::game_page());
    std::vector<std::string> v(1);
    for (const char c : t)
        if (c == '\n') v.emplace_back();
        else if (c != '\r') v.back() += c;
    return v;
}
bool road_file(const std::string& f) {
    const std::string l = low(f);
    return l.size() > 4 && (l.ends_with(".bus") || l.ends_with(".ovh"));
}
bool there(const fs::path& root, const std::string& f) {
    std::error_code ec;
    const fs::path p(wide(f, text_page()));
    return !p.is_absolute() && f.find("..") == std::string::npos && fs::is_regular_file(root / p, ec);
}
std::string file_of(const std::string& line) { return trim(line.substr(0, line.find('\t'))); }

} // namespace

std::vector<TrainFile> installed_trains(const fs::path& root) {
    std::vector<TrainFile> v;
    std::error_code ec;
    for (fs::recursive_directory_iterator it(root / "Trains", fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code e2;
        if (!it->is_regular_file(e2) || low(narrow(it->path().extension().wstring(), CP_UTF8)) != ".zug") continue;
        TrainFile t;
        bool all = true;
        int k = 0;
        for (const auto& l : lines_of(it->path())) { // (a car's file, whether it is turned round, and so on)
            const std::string s = trim(l);
            if (s.empty()) continue;
            if (k++ % 2 == 0) all = all && there(root, s), ++t.cars;
        }
        if (!all || t.cars == 0) continue;
        t.file = narrow(it->path().lexically_relative(root).wstring(), CP_UTF8);
        v.push_back(std::move(t));
    }
    std::sort(v.begin(), v.end(), [](const TrainFile& a, const TrainFile& b) { return low(a.file) < low(b.file); });
    return v;
}

std::string ansi_text(const std::string& a) { return narrow(wide(a, text_page()), CP_UTF8); }

std::vector<std::string> ai_source_maps(const fs::path& root) {
    std::vector<std::string> v;
    std::error_code ec;
    for (fs::directory_iterator it(root / "maps", ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code e2;
        if (fs::is_regular_file(it->path() / "ailists.cfg", e2) && fs::is_regular_file(it->path() / "global.cfg", e2)) v.push_back(narrow(it->path().filename().wstring(), CP_UTF8));
    }
    std::sort(v.begin(), v.end(), [](const std::string& a, const std::string& b) { return low(a) < low(b); });
    return v;
}

AiSource read_ai_source(const fs::path& root, const std::string& map) {
    AiSource s;
    const auto l = lines_of(root / "maps" / wide(map, CP_UTF8) / "ailists.cfg");
    for (std::size_t i = 0; i < l.size(); ++i) {
        const std::string k = trim(l[i]);
        const auto body = [&](std::size_t from) { // up to its [end]
            std::vector<std::string> v;
            for (i = from; i < l.size() && low(trim(l[i])) != "[end]" && trim(l[i]).rfind('[', 0) != 0; ++i)
                if (!trim(l[i]).empty()) v.push_back(l[i]);
            if (i < l.size() && low(trim(l[i])) != "[end]") --i; // (the next group begins without one)
            return v;
        };
        if (k == "[aigroup_2]" && i + 1 < l.size()) {
            const bool alert = low(l[i + 1]).find("emergency") != std::string::npos; // (with their sirens on: not for every street)
            for (const auto& q : body(i + 2)) {
                const std::string f = file_of(q);
                if (alert || !road_file(f)) continue;
                if (!there(root, f)) { ++s.missing; continue; }
                const auto t = q.find('\t');
                const std::string w = t == std::string::npos ? std::string() : trim(q.substr(t));
                if (std::none_of(s.cars.begin(), s.cars.end(), [&](const auto& c) { return low(c.first) == low(f); })) s.cars.push_back({f, w.empty() ? "10" : w});
            }
        } else if (k == "[aigroup_depot]" && i + 2 < l.size()) {
            s.depots.push_back({trim(l[i + 1]), trim(l[i + 2]), {}});
            i += 2;
        } else if (k == "[aigroup_depot_typgroup_2]" && i + 1 < l.size() && !s.depots.empty()) {
            const std::string f = file_of(l[i + 1]);
            auto v = body(i + 2);
            if (!road_file(f)) continue;
            if (!there(root, f)) { ++s.missing; continue; }
            s.depots.back().types.push_back({f, std::move(v)});
        }
    }
    std::erase_if(s.depots, [](const AiDepot& d) { return d.types.empty(); });
    return s;
}

bool use_ai_source(const fs::path& dir, const fs::path& root, const AiPick& pick, const std::string& only_bus) {
    const AiSource s = read_ai_source(root, pick.map);
    std::vector<const AiDepot*> from;
    for (const auto& d : s.depots)
        if (pick.depot == "*" || (!pick.depot.empty() && ansi_text(d.name) == pick.depot)) from.push_back(&d);
    if (s.cars.empty() && from.empty()) return false;
    const auto cfg = dir / "ailists.cfg";
    const auto l = lines_of(cfg);
    std::string o;
    const auto put = [&](const std::string& q) { o += q + "\r\n"; };
    int cars = 0, buses = 0;
    for (std::size_t i = 0; i < l.size(); ++i) {
        const std::string k = trim(l[i]);
        const auto end_of = [&](std::size_t a) { // of a group: the line of its [end], or the last one before the next group
            for (; a < l.size(); ++a) {
                if (low(trim(l[a])) == "[end]") return a;
                if (trim(l[a]).rfind('[', 0) == 0) return a - 1;
            }
            return l.size() - 1;
        };
        if (k == "[aigroup_2]" && i + 1 < l.size() && !s.cars.empty()) {
            const std::size_t e = end_of(i + 2);
            bool road = low(l[i + 1]).find("emergency") == std::string::npos, any = false;
            for (std::size_t a = i + 2; a < e; ++a)
                if (!trim(l[a]).empty()) any = true, road = road && road_file(file_of(l[a]));
            if (road && any) {
                put(l[i]), put(l[i + 1]);
                for (const auto& [f, w] : s.cars) put(f + "\t" + w);
                put("[end]");
                i = e, ++cars;
                continue;
            }
        }
        if (k == "[aigroup_depot]" && i + 2 < l.size() && !from.empty()) {
            // all its kinds of bus, up to the next depot or group of cars
            std::size_t e = i + 3, last = i + 2;
            bool ours = false, trains = false;
            for (; e < l.size(); ++e) {
                const std::string h = trim(l[e]);
                if (h == "[aigroup_depot_typgroup_2]" && e + 1 < l.size()) {
                    const std::string f = file_of(l[e + 1]);
                    ours = ours || only_bus.empty() || low(f) == low(only_bus);
                    trains = trains || !road_file(f);
                    last = e = end_of(e + 2);
                } else if (h.rfind('[', 0) == 0) break;
            }
            if (ours && !trains) {
                put(l[i]), put(l[i + 1]), put(from.front()->hof), put("");
                for (const auto* d : from)
                    for (const auto& [f, numbers] : d->types) {
                        put("[aigroup_depot_typgroup_2]"), put(f);
                        for (const auto& n : numbers) put(n);
                        put("[end]"), put("");
                    }
                i = last, ++buses;
                continue;
            }
        }
        if (i + 1 < l.size() || !l[i].empty()) put(l[i]);
    }
    if (!cars && !buses) return false;
    std::error_code ec;
    const auto fresh = dir / "ailists.cfg.new"; // (put in its place whole: the edit copy shares its files with the map)
    {
        std::ofstream f(fresh, std::ios::binary | std::ios::trunc);
        if (!(f << o)) return false;
    }
    fs::rename(fresh, cfg, ec);
    if (ec) return fs::remove(fresh, ec), false;
    // its parked cars too
    if (cars) {
        std::string p;
        int n = 0;
        for (const auto& q : lines_of(root / "maps" / wide(pick.map, CP_UTF8) / "parklist_p.txt"))
            if (const std::string f = trim(q); low(f).ends_with(".sco") && there(root, f)) p += f + "\r\n", ++n;
        if (n) {
            const auto np = dir / "parklist_p.txt.new";
            const bool ok = static_cast<bool>(std::ofstream(np, std::ios::binary | std::ios::trunc) << p);
            if (ok) fs::rename(np, dir / "parklist_p.txt", ec);
        }
    }
    log::info("ai lists of " + pick.map + ": " + std::to_string(s.cars.size()) + " cars in " + std::to_string(cars) + " groups, buses of " + std::to_string(from.size()) + " depots in " +
              std::to_string(buses) + ", " + std::to_string(s.missing) + " not installed");
    return true;
}

} // namespace omsi::routegen
