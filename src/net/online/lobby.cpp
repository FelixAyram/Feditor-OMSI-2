#include "omsi/online/lobby.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <system_error>

#include "omsi/online/wire.hpp"

namespace omsi::online {
namespace {

char up(char c) { return c >= 'a' && c <= 'z' ? static_cast<char>(c - 32) : c; }
int value(char c) { // Crockford's base 32, as coop_session writes it
    static constexpr std::string_view k = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";
    c = up(c);
    if (c == 'O') c = '0';
    if (c == 'I' || c == 'L') c = '1';
    const auto p = k.find(c);
    return p == k.npos ? -1 : static_cast<int>(p);
}
std::vector<std::uint8_t> bytes_of(std::string_view s, bool& ok) {
    std::vector<std::uint8_t> o;
    std::uint32_t b = 0;
    int n = 0;
    for (const char c : s) {
        if (c == '-') continue;
        const int v = value(c);
        if (v < 0) return ok = false, o;
        b = b << 5 | static_cast<std::uint32_t>(v), n += 5;
        if (n >= 8) o.push_back(static_cast<std::uint8_t>(b >> (n - 8))), n -= 8;
    }
    return ok = true, o;
}
bool starts(std::string_view s, std::string_view with) {
    return s.size() >= with.size() && std::equal(with.begin(), with.end(), s.begin(), [](char a, char b) { return up(a) == up(b); });
}
bool word(char c) { return (c >= '0' && c <= '9') || (up(c) >= 'A' && up(c) <= 'Z'); }
std::uint32_t secret_of(const std::vector<std::uint8_t>& d, std::size_t at) {
    std::uint32_t s = 0;
    for (std::size_t i = 0; i < 4; ++i) s |= static_cast<std::uint32_t>(d[at + i]) << (8 * i);
    return s;
}

} // namespace

bool near_address(std::string_view ip) {
    unsigned a = 0, b = 0, c = 0, d = 0;
    if (std::sscanf(std::string(ip).c_str(), "%u.%u.%u.%u", &a, &b, &c, &d) != 4) return false;
    return a == 10 || a == 127 || (a == 172 && b >= 16 && b < 32) || (a == 192 && b == 168) || (a == 100 && b >= 64 && b < 128) || (a == 169 && b == 254) || a == 26 || a == 25; // (26, 25: Radmin's and Hamachi's)
}
std::string hide_address(std::string_view ip) {
    const auto p = ip.find('.'), q = p == ip.npos ? p : ip.find('.', p + 1);
    return q == ip.npos ? "x.x.x.x" : std::string(ip.substr(0, q)) + ".x.x";
}

Code read_code(std::string_view pasted) {
    Code c;
    pasted = pasted.substr(0, 2000);
    std::string s(pasted);
    for (char& k : s)
        if (k == '\r' || k == '\n' || k == '\t' || k == '"' || k == '\'' || k == '`' || k == '*' || k == '<' || k == '>') k = ' ';
    if (s.find_first_not_of(' ') == s.npos) return c;
    c.is = Code::Is::bad;
    // the code of a tunnel: F4T~words-of-it~SECRET
    for (std::size_t i = 0; i + 4 <= s.size(); ++i) {
        if (!starts(std::string_view(s).substr(i), "F4T~") || (i && word(s[i - 1]))) continue;
        const auto e = s.find(' ', i);
        std::string_view t = std::string_view(s).substr(i, e == s.npos ? s.npos : e - i);
        const auto m = t.find('~', 4);
        if (m == t.npos) return c.is = e == s.npos ? Code::Is::half : Code::Is::bad, c;
        std::string name(t.substr(4, m - 4));
        for (char& k : name) k = k >= 'A' && k <= 'Z' ? static_cast<char>(k + 32) : k;
        auto sec = t.substr(m + 1);
        while (!sec.empty() && !word(sec.back())) sec.remove_suffix(1);
        bool ok = false;
        const auto d = bytes_of(sec, ok);
        // (only a name of one word with hyphens: it goes before ".trycloudflare.com", and nowhere else)
        if (name.empty() || name.size() > 63 || name.front() == '-' || name.back() == '-' || !std::all_of(name.begin(), name.end(), [](char k) { return word(k) || k == '-'; })) return c;
        if (ok && d.size() < 4 && e == s.npos) return c.is = Code::Is::half, c;
        if (!ok || d.size() != 4) return c;
        c.is = Code::Is::tunnel, c.host = name, c.secret = secret_of(d, 0), c.port = 443;
        c.text = "F4T~" + name + "~";
        for (const char k : sec) c.text += up(k);
        return c;
    }
    // F4-XXXX-XXXX-XXXX-XXXX
    for (std::size_t i = 0; i + 2 <= s.size(); ++i) {
        if (!starts(std::string_view(s).substr(i), "F4") || (i && word(s[i - 1]))) continue;
        std::string t;
        std::size_t k = i + 2;
        for (; k < s.size() && t.size() < 17; ++k) {
            if (s[k] == '-' || s[k] == ' ') continue;
            if (value(s[k]) < 0) break;
            t += up(s[k]);
            if (t.size() == 16) break;
        }
        if (t.size() < 16) {
            if (k >= s.size()) c.is = Code::Is::half;
            continue;
        }
        bool ok = false;
        const auto d = bytes_of(t, ok);
        if (!ok || d.size() < 10) continue;
        c.host = std::to_string(d[0]) + "." + std::to_string(d[1]) + "." + std::to_string(d[2]) + "." + std::to_string(d[3]);
        c.port = static_cast<std::uint16_t>(d[4] << 8 | d[5]), c.secret = secret_of(d, 6);
        if (c.port == 0 || d[0] == 0 || d[0] >= 224) return c; // (nobody's address)
        c.is = Code::Is::direct, c.nearby = near_address(c.host);
        c.text = "F4-" + t.substr(0, 4) + "-" + t.substr(4, 4) + "-" + t.substr(8, 4) + "-" + t.substr(12, 4);
        return c;
    }
    return c;
}

void Recents::add(Recent r) {
    r.name = clean_text(r.name, 32), r.map = clean_text(r.map, 60);
    const Code c = read_code(r.code);
    if (c.is != Code::Is::direct && c.is != Code::Is::tunnel) return;
    r.code = c.text;
    std::erase_if(v_, [&](const Recent& o) { return o.code == r.code || (o.name == r.name && o.map == r.map && o.mine == r.mine); });
    v_.insert(v_.begin(), std::move(r));
    if (v_.size() > 12) v_.resize(12);
}
void Recents::forget(std::size_t i) {
    if (i < v_.size()) v_.erase(v_.begin() + static_cast<std::ptrdiff_t>(i));
}
void Recents::load(const std::filesystem::path& f) {
    v_.clear();
    std::ifstream in(f, std::ios::binary);
    std::vector<Recent> read;
    for (std::string l; read.size() < 12 && std::getline(in, l);) {
        if (!l.empty() && l.back() == '\r') l.pop_back();
        std::array<std::string, 5> p;
        std::size_t k = 0;
        for (const char c : l)
            if (c == '\t') {
                if (++k == p.size()) break;
            } else p[k] += c;
        if (k != 4) continue;
        read.push_back({p[0], p[3], p[4], std::strtoll(p[1].c_str(), nullptr, 10), p[2] == "1"});
    }
    for (auto it = read.rbegin(); it != read.rend(); ++it) add(*it);
}
bool Recents::save(const std::filesystem::path& f) const {
    auto part = f;
    part += ".part";
    {
        std::ofstream o(part, std::ios::binary | std::ios::trunc);
        for (const auto& r : v_) o << r.code << '\t' << r.when << '\t' << (r.mine ? 1 : 0) << '\t' << r.name << '\t' << r.map << '\n';
        if (!o) return false;
    }
    std::error_code ec;
    std::filesystem::rename(part, f, ec);
    return !ec;
}

const char* trouble_code(Trouble t) {
    switch (t) {
    case Trouble::full: return "full";
    case Trouble::old_code: return "code";
    case Trouble::other_version: return "version";
    case Trouble::too_many_tries: return "tries";
    case Trouble::kicked: return "kicked";
    case Trouble::taken: return "taken";
    default: return "";
    }
}
Trouble trouble_of_reject(std::string_view w) {
    for (const Trouble t : {Trouble::full, Trouble::old_code, Trouble::other_version, Trouble::too_many_tries, Trouble::kicked, Trouble::taken})
        if (w == trouble_code(t)) return t;
    // (a host of before says it in Spanish)
    if (w.find("llena") != w.npos) return Trouble::full;
    if (w.find("invalido") != w.npos) return Trouble::old_code;
    if (w.find("ersion") != w.npos) return Trouble::other_version;
    return Trouble::refused;
}
bool worth_again(Trouble t) { return t == Trouble::lost || t == Trouble::no_answer || t == Trouble::taken; }

void Again::lost(double now) { on_ = true, out_ = false, n_ = 0, since_ = now, next_ = now + 1.0; }
bool Again::due(double now) {
    if (!on_ || out_ || now < next_) return false;
    out_ = true, ++n_;
    return true;
}
void Again::failed(double now) {
    if (!on_) return;
    out_ = false;
    next_ = now + (std::min)(15.0, static_cast<double>(1 << (std::min)(n_, 4)));
    if (next_ - since_ > kGiveUp) on_ = false;
}
double Again::next(double now) const { return on_ && !out_ ? (std::max)(0.0, next_ - now) : 0.0; }

void Gate::wrong(const std::string& a, double now) {
    if (who_.size() > 4096) std::erase_if(who_, [&](const auto& q) { return now - q.second.since > 60.0; });
    if (who_.size() > 8192) return;
    auto& t = who_[a];
    if (now - t.since > 60.0) t = {0, now};
    ++t.n;
}
bool Gate::shut(const std::string& a, double now) {
    const auto it = who_.find(a);
    // (through the tunnel everybody comes from this very computer: more are let by, and still it would take centuries)
    return it != who_.end() && now - it->second.since <= 60.0 && it->second.n >= (a.rfind("127.", 0) == 0 ? 30 : 8);
}

} // namespace omsi::online
