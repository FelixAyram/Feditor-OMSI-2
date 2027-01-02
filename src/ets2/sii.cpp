#include "ets2/sii.hpp"

#include <cstdlib>
#undef near // (windows.h)
#undef far
#undef small

namespace omsi::ets2 {

const std::string& Unit::one(const std::string& k) const {
    static const std::string none;
    const auto it = v.find(k);
    return it == v.end() || it->second.empty() ? none : it->second[0];
}
const std::vector<std::string>& Unit::all(const std::string& k) const {
    static const std::vector<std::string> none;
    const auto it = v.find(k);
    return it == v.end() ? none : it->second;
}
double sii_number(const std::string& s) {
    if (s.size() == 9 && s[0] == '&') {
        const u32 b = static_cast<u32>(std::strtoul(s.c_str() + 1, nullptr, 16));
        float f;
        std::memcpy(&f, &b, 4);
        return std::isfinite(f) ? f : 0;
    }
    const double d = std::strtod(s.c_str(), nullptr);
    return std::isfinite(d) ? d : 0;
}
double Unit::num(const std::string& k, double other) const {
    const std::string& s = one(k);
    return s.empty() ? other : sii_number(s);
}

std::vector<Unit> parse_sii(const std::string& t, bool* locked) {
    std::vector<Unit> out;
    if (t.rfind("ScsC", 0) == 0 || t.rfind("3nK", 0) == 0 || t.rfind("BSII", 0) == 0 || t.find('\0') != std::string::npos) {
        if (locked) *locked = true;
        return out;
    }
    // words, strings and the signs { } : on their own
    struct Word {
        std::string s;
        int line;
    };
    std::vector<Word> w;
    int line = 0;
    for (std::size_t i = t.rfind("\xEF\xBB\xBF", 0) == 0 ? 3 : 0; i < t.size();) {
        const char c = t[i];
        if (c == '\n') ++line, ++i;
        else if (c == ' ' || c == '\t' || c == '\r' || c == ',' || c == ';') ++i;
        else if (c == '#' || (c == '/' && i + 1 < t.size() && t[i + 1] == '/')) {
            while (i < t.size() && t[i] != '\n') ++i;
        } else if (c == '/' && i + 1 < t.size() && t[i + 1] == '*') {
            const auto e = t.find("*/", i + 2);
            i = e == std::string::npos ? t.size() : e + 2;
        } else if (c == '{' || c == '}' || c == ':' || c == '(' || c == ')') {
            if (c != '(' && c != ')') w.push_back({std::string(1, c), line});
            ++i;
        } else if (c == '"') {
            std::string s = "\"";
            for (++i; i < t.size() && t[i] != '"'; ++i) {
                if (t[i] == '\\' && i + 1 < t.size() && (t[i + 1] == '"' || t[i + 1] == '\\')) ++i;
                s += t[i];
            }
            ++i;
            w.push_back({s, line});
        } else {
            std::string s;
            while (i < t.size() && !std::strchr(" \t\r\n,;{}:()\"", t[i])) s += t[i++];
            if (s.empty()) ++i; // (a zero byte)
            else w.push_back({s, line});
        }
    }
    const auto plain = [](const std::string& s) { return !s.empty() && s[0] == '"' ? s.substr(1) : s; };
    Unit* u = nullptr;
    for (std::size_t i = 0; i < w.size(); ++i) {
        const std::string& s = w[i].s;
        if (s == "}") u = nullptr;
        else if (s == "{" || s == ":") continue;
        else if (i + 1 < w.size() && w[i + 1].s == ":") {
            if (i + 3 < w.size() && w[i + 3].s == "{" && !u) {
                out.emplace_back();
                u = &out.back();
                u->kind = s;
                u->name = plain(w[i + 2].s);
                i += 3;
            } else {
                const int l = w[i + 1].line;
                std::string key = s;
                if (const auto b = key.find('['); b != std::string::npos) key.resize(b);
                std::size_t k = i + 2;
                for (; k < w.size() && w[k].line == l && w[k].s != "}" && w[k].s != "{"; ++k)
                    if (u && w[k].s != ":") u->v[key].push_back(plain(w[k].s)); // (all of a vector's numbers)
                i = k - 1;
            }
        }
    }
    return out;
}

static void expand(Files& f, const std::string& path, std::string& out, int depth, int* locked) {
    const auto s = f.read(path);
    if (!s) return;
    if (s->rfind("ScsC", 0) == 0 || s->rfind("3nK", 0) == 0) {
        if (locked) ++*locked;
        return;
    }
    const auto cut = path.rfind('/');
    const std::string dir = cut == std::string::npos ? std::string() : path.substr(0, cut + 1);
    for (std::size_t i = 0; i < s->size();) {
        std::size_t e = s->find('\n', i);
        if (e == std::string::npos) e = s->size();
        const std::string l = s->substr(i, e - i);
        i = e + 1;
        const auto a = l.find("@include");
        const auto q = a == std::string::npos ? a : l.find('"', a), r = q == std::string::npos ? q : l.find('"', q + 1);
        if (r != std::string::npos && l.find_first_not_of(" \t\xEF\xBB\xBF") == a) {
            const std::string inc = l.substr(q + 1, r - q - 1);
            if (depth < 8) expand(f, clean_path(!inc.empty() && inc[0] == '/' ? inc : dir + inc), out, depth + 1, locked);
            continue;
        }
        out += l;
        out += '\n';
    }
}
std::vector<Unit> load_sii(Files& f, const std::string& path, int* locked) {
    std::string t;
    expand(f, clean_path(path), t, 0, locked);
    bool l = false;
    auto u = parse_sii(t, &l);
    if (l && locked) ++*locked;
    return u;
}
std::vector<Unit> load_defs(Files& f, const std::string& dir, const std::string& start, int* locked) {
    std::vector<Unit> all;
    for (const auto& e : f.list(dir)) {
        if (e.dir || e.name.rfind(start, 0) != 0 || e.name.size() < 4 || e.name.substr(e.name.size() - 4) != ".sii") continue;
        const char c = e.name.size() > start.size() ? e.name[start.size()] : '.';
        if (c != '.' && c != '_') continue;
        auto u = load_sii(f, dir + "/" + e.name, locked);
        all.insert(all.end(), std::make_move_iterator(u.begin()), std::make_move_iterator(u.end()));
    }
    return all;
}

} // namespace omsi::ets2
