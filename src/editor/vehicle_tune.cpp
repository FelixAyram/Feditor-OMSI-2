#include "omsi/vehicle_tune.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <optional>
#include <system_error>

namespace omsi::vehicle_tune {
namespace {

namespace fs = std::filesystem;

struct Text { // as it was written: what is not touched comes out byte for byte
    bool wide = false; // UTF-16 (little end first)
    std::u16string s;
};
std::optional<Text> text_of(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    if (!f) return std::nullopt;
    std::string b;
    for (char buf[65536]; f.read(buf, sizeof buf) || f.gcount();) {
        b.append(buf, static_cast<std::size_t>(f.gcount()));
        if (b.size() > 16u * 1024 * 1024) return std::nullopt;
    }
    Text t;
    std::size_t none = 0;
    const std::size_t n = (std::min)(b.size(), std::size_t{4096});
    for (std::size_t i = 1; i < n; i += 2) none += b[i] == 0;
    t.wide = (b.size() >= 2 && static_cast<unsigned char>(b[0]) == 0xFF && static_cast<unsigned char>(b[1]) == 0xFE) || (n >= 8 && none * 4 > n);
    const auto u = [&](std::size_t i) { return static_cast<char16_t>(static_cast<unsigned char>(b[i])); };
    if (t.wide)
        for (std::size_t i = 0; i + 1 < b.size(); i += 2) t.s += static_cast<char16_t>(u(i) | u(i + 1) << 8);
    else
        for (std::size_t i = 0; i < b.size(); ++i) t.s += u(i);
    return t;
}
std::string bytes_of(const Text& t) {
    std::string b;
    for (const char16_t c : t.s) {
        b += static_cast<char>(c & 255);
        if (t.wide) b += static_cast<char>(c >> 8);
    }
    return b;
}
struct Line {
    std::size_t at, n; // without its end nor the blanks around it
};
std::vector<Line> lines_of(const std::u16string& s) {
    std::vector<Line> v;
    for (std::size_t i = 0; i < s.size();) {
        std::size_t e = s.find(u'\n', i);
        if (e == s.npos) e = s.size();
        std::size_t a = i, b = e;
        if (i == 0 && a < b && s[a] == 0xFEFF) ++a;
        while (a < b && (s[a] == u' ' || s[a] == u'\t')) ++a;
        while (b > a && (s[b - 1] == u' ' || s[b - 1] == u'\t' || s[b - 1] == u'\r')) --b;
        v.push_back({a, b - a});
        i = e + 1;
    }
    return v;
}
std::string plain(const Text& t, const Line& l) {
    std::string o;
    for (std::size_t i = 0; i < l.n; ++i) {
        const char16_t c = t.s[l.at + i];
        if (c < 0x80) o += static_cast<char>(c);
        else if (c < 0x800) o += static_cast<char>(0xC0 | c >> 6), o += static_cast<char>(0x80 | (c & 63));
        else o += static_cast<char>(0xE0 | c >> 12), o += static_cast<char>(0x80 | (c >> 6 & 63)), o += static_cast<char>(0x80 | (c & 63));
    }
    return o;
}
std::optional<double> number(const std::string& s) {
    if (s.empty() || s.size() > 40 || s.find_first_not_of("0123456789+-.eE") != s.npos) return std::nullopt;
    char* e = nullptr;
    const double d = std::strtod(s.c_str(), &e);
    return *e || !std::isfinite(d) ? std::nullopt : std::optional<double>(d);
}
std::string written(double v) {
    char b[48];
    std::snprintf(b, sizeof b, std::fabs(v) < 1e7 ? "%.6f" : "%.0f", v);
    std::string s(b);
    if (s.find('.') != s.npos) {
        while (s.back() == '0') s.pop_back();
        if (s.back() == '.') s.pop_back();
    }
    return s == "-0" ? "0" : s;
}

struct Known {
    const char *name, *tag;
    std::size_t line; // after the tag
    double lo, hi;
    const char* about;
};
constexpr Known kKnown[] = {
    {"mass_t", "[mass]", 0, 0.2, 200, "mass, tonnes"},
    {"inertia_x", "[momentofintertia]", 0, 0.01, 1e6, "moment of inertia, t m2 (pitching)"},
    {"inertia_y", "[momentofintertia]", 1, 0.01, 1e6, "moment of inertia, t m2 (turning)"},
    {"inertia_z", "[momentofintertia]", 2, 0.01, 1e6, "moment of inertia, t m2 (rolling)"},
    {"width", "[boundingbox]", 0, 0.5, 6, "width of its box, m"},
    {"length", "[boundingbox]", 1, 0.5, 40, "length of its box, m"},
    {"height", "[boundingbox]", 2, 0.5, 7, "height of its box, m"},
    {"gravity_height", "[schwerpunkt]", 0, 0, 5, "height of the centre of gravity, m"},
    {"rolling_resistance", "[rollwiderstand]", 0, 0, 1e6, "rolling resistance, N"},
    {"pivot", "[rot_pnt_long]", 0, -30, 30, "where along the vehicle it turns about, m"},
    {"inverse_turning_radius", "[inv_min_turnradius]", 0, 0.01, 1, "1 / the smallest turning radius, 1/m (more: it turns tighter)"},
};
struct KnownAxle {
    const char *name, *key;
    double lo, hi;
    const char* about;
};
constexpr KnownAxle kAxle[] = {
    {"position", "achse_long", -30, 30, "its place along the vehicle, m"},
    {"width_outside", "achse_maxwidth", 0.5, 5, "width over the tyres, m"},
    {"width_inside", "achse_minwidth", 0, 5, "width between the tyres, m"},
    {"wheel_diameter", "achse_raddurchmesser", 0.2, 3, "wheel diameter, m"},
    {"spring", "achse_feder", 1, 1e5, "stiffness of its springs, kN/m"},
    {"max_force", "achse_maxforce", 1, 1e5, "most force of its springs, kN"},
    {"damper", "achse_daempfer", 0, 1e5, "its dampers"},
    {"driven", "achse_antrieb", 0, 1, "1: the engine drives it"},
};
struct Found {
    Number n;
    std::vector<std::size_t> lines; // where it is written (a tag may be there more than once)
    double lo = -1e9, hi = 1e9;
};
std::vector<Found> numbers_of_bus(const Text& t, const std::vector<Line>& l) {
    std::vector<Found> out;
    const auto add = [&](const std::string& name, const std::string& about, double v, std::size_t line, double lo, double hi) {
        for (auto& f : out)
            if (f.n.name == name) return f.lines.push_back(line);
        out.push_back({{name, v, about}, {line}, lo, hi});
    };
    int axle = 0;
    for (std::size_t i = 0; i < l.size(); ++i) {
        const auto tag = plain(t, l[i]);
        if (tag.empty() || tag[0] != '[') continue;
        for (const auto& k : kKnown)
            if (tag == k.tag && i + 1 + k.line < l.size()) {
                bool all = true; // (the ones before it too: else it is another thing)
                for (std::size_t q = 0; q <= k.line; ++q) all = all && number(plain(t, l[i + 1 + q]));
                if (all) add(k.name, k.about, *number(plain(t, l[i + 1 + k.line])), i + 1 + k.line, k.lo, k.hi);
            }
        if (tag != "[newachse]") continue;
        ++axle;
        for (std::size_t j = i + 1; j + 1 < l.size(); ++j) {
            const auto key = plain(t, l[j]);
            if (!key.empty() && key[0] == '[') break;
            for (const auto& k : kAxle)
                if (key == k.key)
                    if (const auto v = number(plain(t, l[j + 1]))) {
                        add("axle" + std::to_string(axle) + "_" + k.name, k.about, *v, j + 1, k.lo, k.hi), ++j;
                        break;
                    }
        }
    }
    return out;
}
std::vector<Found> numbers_of_const(const Text& t, const std::vector<Line>& l) {
    std::vector<Found> out;
    for (std::size_t i = 0; i + 1 < l.size(); ++i) {
        if (plain(t, l[i]) != "[const]") continue;
        std::size_t j = i + 1;
        const auto skip = [&] {
            while (j < l.size() && (l[j].n == 0 || t.s[l[j].at] == u'\'')) ++j;
        };
        skip();
        if (j >= l.size()) break;
        const auto name = plain(t, l[j++]);
        skip();
        if (j >= l.size() || name.empty() || name[0] == '[') continue;
        if (const auto v = number(plain(t, l[j]))) out.push_back({{"const:" + name, *v, {}}, {j}});
    }
    return out;
}
struct ConstFile {
    std::string said; // as the .bus writes it
    std::size_t line;
    fs::path at;
};
// Its [constfile]s; only those inside Vehicles are followed
std::vector<ConstFile> const_files(const fs::path& bus, const Text& t, const std::vector<Line>& l) {
    std::vector<ConstFile> v;
    for (std::size_t i = 0; i + 1 < l.size(); ++i) {
        if (plain(t, l[i]) != "[constfile]") continue;
        const auto n = number(plain(t, l[i + 1]));
        for (std::size_t k = 0; n && k < 64 && static_cast<double>(k) < *n && i + 2 + k < l.size(); ++k) {
            const auto said = plain(t, l[i + 2 + k]);
            std::string way = said;
            std::replace(way.begin(), way.end(), '\\', '/');
            if (said.empty() || said[0] == '[' || way[0] == '/' || way.find(':') != way.npos) continue;
            int depth = 2; // (Vehicles\<folder>\: one up is another vehicle's folder, more is outside)
            bool fine = true;
            const fs::path p(std::u8string(way.begin(), way.end()));
            for (const auto& part : p) {
                if (part == "..") fine = fine && --depth >= 1;
                else if (part != ".") ++depth;
            }
            if (fine) v.push_back({said, i + 2 + k, (bus.parent_path() / p).lexically_normal()});
        }
    }
    return v;
}
void replace(Text& t, std::vector<std::pair<Line, std::string>> v) { // from the end, so that the places hold
    std::sort(v.begin(), v.end(), [](const auto& a, const auto& b) { return a.first.at > b.first.at; });
    for (const auto& [l, s] : v) t.s.replace(l.at, l.n, std::u16string(s.begin(), s.end()));
}
bool fine_name(const std::string& s) {
    return !s.empty() && s.size() <= 40 && std::all_of(s.begin(), s.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-'; });
}
bool there(const fs::path& p) {
    std::error_code ec;
    return fs::exists(p, ec) || ec;
}

} // namespace

std::string read(const fs::path& bus, Vehicle& v) {
    v = {};
    v.bus = bus;
    const auto t = text_of(bus);
    if (!t) return "that vehicle cannot be read";
    const auto l = lines_of(t->s);
    for (std::size_t i = 0; i + 2 < l.size(); ++i)
        if (plain(*t, l[i]) == "[friendlyname]") v.maker = plain(*t, l[i + 1]), v.model = plain(*t, l[i + 2]);
    for (auto& f : numbers_of_bus(*t, l)) v.numbers.push_back(std::move(f.n));
    for (const auto& c : const_files(bus, *t, l))
        if (const auto q = text_of(c.at))
            for (auto& f : numbers_of_const(*q, lines_of(q->s)))
                if (std::none_of(v.numbers.begin(), v.numbers.end(), [&](const Number& n) { return n.name == f.n.name; })) v.numbers.push_back(std::move(f.n));
    return v.numbers.empty() ? "no numbers were found in that vehicle" : "";
}

std::string prepare(const fs::path& bus, const std::string& name, const std::vector<std::pair<std::string, double>>& changes, std::vector<File>& files) {
    files.clear();
    if (!fine_name(name)) return "the copy's name may have only letters, digits, - and _ (at most 40)";
    if (changes.empty()) return "say what to change";
    auto t = text_of(bus);
    if (!t) return "that vehicle cannot be read";
    const auto l = lines_of(t->s);
    const auto own = [&](const fs::path& p) { // beside it
        fs::path q = p.stem();
        q += "_" + name;
        q += p.extension();
        return p.parent_path() / q;
    };
    const auto of_bus = numbers_of_bus(*t, l);
    std::vector<std::pair<Line, std::string>> in_bus;
    struct Consts {
        ConstFile f;
        Text t;
        std::vector<Line> l;
        std::vector<Found> has;
        std::vector<std::pair<Line, std::string>> now;
    };
    std::vector<Consts> consts;
    for (auto& c : const_files(bus, *t, l))
        if (auto q = text_of(c.at)) {
            Consts k{std::move(c), std::move(*q), {}, {}, {}};
            k.l = lines_of(k.t.s), k.has = numbers_of_const(k.t, k.l);
            consts.push_back(std::move(k));
        }
    for (std::size_t i = 0; i < changes.size(); ++i) {
        const auto& [what, value] = changes[i];
        if (!std::isfinite(value)) return what.substr(0, 60) + " must be a number";
        if (std::any_of(changes.begin(), changes.begin() + static_cast<std::ptrdiff_t>(i), [&, w = what](const auto& q) { return q.first == w; })) return what.substr(0, 60) + " is there twice";
        bool done = false;
        const auto put = [&](const std::vector<Found>& has, const std::vector<Line>& at, std::vector<std::pair<Line, std::string>>& now) -> std::string {
            for (const auto& f : has) {
                if (f.n.name != what) continue;
                if (value < f.lo || value > f.hi) return what + " must be from " + written(f.lo) + " to " + written(f.hi);
                for (const auto k : f.lines) now.push_back({at[k], written(value)});
                done = true;
            }
            return {};
        };
        if (auto why = put(of_bus, l, in_bus); !why.empty()) return why;
        for (auto& c : consts)
            if (auto why = put(c.has, c.l, c.now); !why.empty()) return why;
        if (!done) return "this vehicle has no \"" + what.substr(0, 60) + "\": take the names from read_vehicle";
    }
    for (auto& c : consts) {
        if (c.now.empty()) continue;
        // (always beside its own vehicle, also when the original's is in another folder: nothing is left in a third one)
        const auto f = bus.parent_path() / own(c.f.at).filename();
        if (there(f)) return "there is already a copy with that name: choose another";
        if (std::any_of(files.begin(), files.end(), [&](const File& q) { return q.at == f; })) return "two of its files have the same name: those constants cannot be changed together";
        replace(c.t, std::move(c.now));
        const auto u = f.filename().u8string();
        in_bus.push_back({l[c.f.line], {}});
        files.push_back({f, bytes_of(c.t)});
        // (its name may have letters that are not ASCII: taken from what the .bus says)
        const auto cut = c.f.said.find_last_of("\\/");
        std::string leaf = cut == c.f.said.npos ? c.f.said : c.f.said.substr(cut + 1);
        const auto dot = leaf.rfind('.');
        leaf.insert(dot == leaf.npos ? leaf.size() : dot, "_" + name);
        if (std::any_of(leaf.begin(), leaf.end(), [](char x) { return static_cast<unsigned char>(x) >= 0x80; })) return "a file of its scripts has letters that cannot be copied safely";
        in_bus.back().second = leaf;
    }
    for (std::size_t i = 0; i + 2 < l.size(); ++i) // (so that it can be told from the other in the lists)
        if (plain(*t, l[i]) == "[friendlyname]" && l[i + 2].n && t->s[l[i + 2].at] != u'[') in_bus.push_back({{l[i + 2].at + l[i + 2].n, 0}, " (" + name + ")"});
    replace(*t, std::move(in_bus));
    const auto f = own(bus);
    if (there(f)) return "there is already a copy with that name: choose another";
    files.push_back({f, bytes_of(*t)});
    return {};
}

std::string write(const std::vector<File>& files) {
    for (const auto& f : files)
        if (there(f.at)) return "there is already a file with that name";
    std::error_code ec;
    for (std::size_t i = 0; i < files.size(); ++i) {
        std::ofstream o(files[i].at, std::ios::binary | std::ios::trunc);
        o.write(files[i].bytes.data(), static_cast<std::streamsize>(files[i].bytes.size()));
        o.close();
        if (o) continue;
        for (std::size_t k = 0; k <= i; ++k) fs::remove(files[k].at, ec);
        return "the copy could not be written";
    }
    return {};
}

} // namespace omsi::vehicle_tune
