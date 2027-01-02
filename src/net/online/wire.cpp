#include "omsi/online/wire.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace omsi::online {
namespace {

constexpr std::uint32_t kMark = 0x31504F46u; // "FOP1"
constexpr int kTile = 100000;                // no map has as many tiles
constexpr float kFar = 4000.f;               // m: more than any tile
constexpr std::int64_t kLongAgo = 1ll << 42; // ms: any clock a program may have

char low(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; }
bool same(std::string_view a, std::string_view b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) { return low(x) == low(y); });
}
bool ends(std::string_view s, std::string_view e) { return s.size() > e.size() && same(s.substr(s.size() - e.size()), e); }

std::int16_t part_of(float v, float unit) { return static_cast<std::int16_t>((std::clamp)(std::lround(v / unit), -32767l, 32767l)); }
float turned(float deg) { // -180..180
    if (!std::isfinite(deg)) return 0.f;
    return std::remainder(deg, 360.f);
}
float sound(float v, float lo, float hi) { return std::isfinite(v) ? (std::clamp)(v, lo, hi) : 0.f; }

// the letter that begins at i: how many bytes, 0 if it is none; and which
std::size_t letter(std::string_view s, std::size_t i, std::uint32_t& c) {
    const auto at = [&](std::size_t k) { return static_cast<unsigned char>(s[k]); };
    const unsigned char a = at(i);
    const std::size_t n = a < 0x80 ? 1 : a >= 0xC2 && a < 0xE0 ? 2 : a >= 0xE0 && a < 0xF0 ? 3 : a >= 0xF0 && a < 0xF5 ? 4 : 0;
    if (n == 0 || i + n > s.size()) return 0;
    c = n == 1 ? a : a & (0xFFu >> (n + 1));
    for (std::size_t k = 1; k < n; ++k) {
        if ((at(i + k) & 0xC0) != 0x80) return 0;
        c = c << 6 | (at(i + k) & 0x3Fu);
    }
    if ((n == 3 && c < 0x800) || (n == 4 && c < 0x10000) || c > 0x10FFFF || (c >= 0xD800 && c < 0xE000)) return 0;
    return n;
}

} // namespace

void Writer::f32(float v) {
    std::uint32_t u = 0;
    std::memcpy(&u, &v, 4);
    u32(u);
}
void Writer::str(std::string_view s) {
    s = s.substr(0, 65535);
    u16(static_cast<std::uint16_t>(s.size()));
    b += s;
}
std::uint8_t Reader::u8() {
    if (!ok || p >= b.size()) return ok = false, std::uint8_t{0};
    return static_cast<std::uint8_t>(b[p++]);
}
std::uint16_t Reader::u16() {
    const unsigned a = u8(), c = u8();
    return static_cast<std::uint16_t>(a | c << 8);
}
std::uint32_t Reader::u32() {
    const std::uint32_t a = u16(), c = u16();
    return a | c << 16;
}
std::uint64_t Reader::u64() {
    const std::uint64_t a = u32(), c = u32();
    return a | c << 32;
}
float Reader::f32(float lo, float hi) {
    const std::uint32_t u = u32();
    float v = 0.f;
    std::memcpy(&v, &u, 4);
    if (!std::isfinite(v) || v < lo || v > hi) return ok = false, 0.f;
    return v;
}
std::string Reader::str(std::size_t most) {
    const std::size_t n = u16();
    if (!ok || n > most || b.size() - p < n) return ok = false, std::string{};
    std::string s(b.substr(p, n));
    p += n;
    return s;
}

std::string safe_rel(std::string_view path, std::string_view folder, std::initializer_list<std::string_view> endings) {
    if (path.empty() || path.size() > 260) return {};
    std::string s(path);
    for (char& c : s)
        if (c == '/') c = '\\';
    for (std::size_t i = 0; i < s.size();) { // (UTF-8, and nothing Windows gives another meaning to)
        std::uint32_t c = 0;
        const auto n = letter(s, i, c);
        if (n == 0 || c < 32 || c == 127 || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || c == '|' || (c >= 0x80 && c < 0xA0) || (c >= 0x202A && c <= 0x202E) || (c >= 0x2066 && c <= 0x2069)) return {};
        i += n;
    }
    bool first = true;
    for (std::size_t b = 0; b <= s.size();) {
        const auto e = (std::min)(s.find('\\', b), s.size());
        const std::string_view part = std::string_view(s).substr(b, e - b);
        if (part.empty() || part.back() == '.' || part.back() == ' ' || part.front() == ' ') return {}; // (also "." and "..")
        if (first && !same(part, folder)) return {};
        first = false;
        const auto stem = part.substr(0, part.find('.'));
        for (const char* d : {"con", "prn", "aux", "nul", "conin$", "conout$"})
            if (same(stem, d)) return {};
        if (stem.size() == 4 && (same(stem.substr(0, 3), "com") || same(stem.substr(0, 3), "lpt")) && stem[3] >= '0' && stem[3] <= '9') return {};
        b = e + 1;
    }
    if (s.find('\\') == s.npos) return {};
    return std::any_of(endings.begin(), endings.end(), [&](std::string_view e) { return ends(s, e); }) ? s : std::string{};
}

std::string clean_text(std::string_view s, std::size_t most, bool lines) {
    std::string o;
    std::size_t n = 0;
    int ends_ = 0;
    bool space = true; // (none at the beginning)
    for (std::size_t i = 0; i < s.size() && n < most;) {
        std::uint32_t c = 0;
        const auto k = letter(s, i, c);
        if (k == 0) { // not UTF-8
            ++i, ++n, o += '?', ends_ = 0, space = false;
            continue;
        }
        const auto was = s.substr(i, k);
        i += k;
        if (c == '\n' && lines) {
            if (o.empty() || ++ends_ > 2) continue;
            o += '\n', ++n, space = true;
            continue;
        }
        if (c == '\t' || c == '\n' || c == 0xA0 || c == 0x3000 || (c >= 0x2000 && c <= 0x200A)) c = ' ';
        if (c == ' ') {
            if (space) continue;
            o += ' ', ++n, space = true;
            continue;
        }
        if (c < 32 || (c >= 127 && c < 0xA0) || c == 0xAD || c == 0x61C || (c >= 0x200B && c <= 0x200F && c != 0x200D) || (c >= 0x2028 && c <= 0x202E) || (c >= 0x2060 && c <= 0x206F) || c == 0xFEFF ||
            (c >= 0xFFF0 && c <= 0xFFFF) || (c >= 0xE0000 && c <= 0xE0FFF))
            continue; // (nothing to be seen, or it turns the rest round)
        if (c >= 0x300 && c < 0x370) { // (a letter under a heap of accents covers the lines beside it)
            std::size_t heap = 0;
            for (std::size_t q = o.size(); q >= 2 && ((static_cast<unsigned char>(o[q - 2]) & 0xFE) == 0xCC || static_cast<unsigned char>(o[q - 2]) == 0xCD); q -= 2) ++heap;
            if (heap >= 2) continue;
        }
        o += was, ++n, ends_ = 0, space = false;
    }
    while (!o.empty() && (o.back() == ' ' || o.back() == '\n')) o.pop_back();
    return o;
}

bool safe_id(std::string_view g) {
    return g.size() >= 8 && g.size() <= 64 && std::all_of(g.begin(), g.end(), [](char c) { return (c >= '0' && c <= '9') || (low(c) >= 'a' && low(c) <= 'z'); });
}

std::optional<Kind> kind_of(std::string_view b) {
    if (b.empty()) return {};
    const auto k = static_cast<std::uint8_t>(b[0]);
    if (k < static_cast<std::uint8_t>(Kind::hello) || k > static_cast<std::uint8_t>(Kind::health)) return {};
    return static_cast<Kind>(k);
}

namespace {
void begin(Writer& w, Kind k) { w.u8(static_cast<std::uint8_t>(k)); }
bool begins(Reader& r, Kind k) { return r.u8() == static_cast<std::uint8_t>(k) && r.ok; }
std::int64_t moment(Reader& r) {
    const auto t = static_cast<std::int64_t>(r.u64());
    if (t < -kLongAgo || t > kLongAgo) return r.fail(), 0;
    return t;
}
std::int32_t tile(Reader& r) {
    const auto t = r.i32();
    if (t < -kTile || t > kTile) return r.fail(), 0;
    return t;
}
int player(Reader& r) {
    const int u = r.u8();
    if (u >= kPlayers) r.fail();
    return u;
}
void player(Writer& w, int u) { w.u8(static_cast<std::uint8_t>(u < 0 || u >= kPlayers ? 0 : u)); }
} // namespace

std::string write(const State& s) {
    Writer w;
    begin(w, Kind::state), player(w, s.user);
    w.u32(s.seq), w.u64(static_cast<std::uint64_t>(s.at)), w.i32(s.gx), w.i32(s.gy);
    w.f32(sound(s.x, -kFar, kFar)), w.f32(sound(s.y, -kFar, kFar)), w.f32(sound(s.z, -2000.f, 12000.f));
    w.i16(part_of(turned(s.heading), 0.0055f)), w.i16(part_of(turned(s.pitch), 0.0055f)), w.i16(part_of(turned(s.roll), 0.0055f));
    for (const float v : {s.vx, s.vy, s.vz}) w.i16(part_of(sound(v, -100.f, 100.f), 0.01f));
    w.i16(part_of(sound(s.turn, -300.f, 300.f), 0.01f));
    w.i16(part_of(sound(s.steer, -1.f, 1.f), 0.0001f));
    w.u16(s.card), w.u16(s.flags);
    return std::move(w.b);
}
std::optional<State> read_state(std::string_view b) {
    Reader r(b);
    State s;
    if (!begins(r, Kind::state)) return {};
    s.user = player(r);
    s.seq = r.u32(), s.at = moment(r), s.gx = tile(r), s.gy = tile(r);
    s.x = r.f32(-kFar, kFar), s.y = r.f32(-kFar, kFar), s.z = r.f32(-2000.f, 12000.f);
    s.heading = r.i16() * 0.0055f, s.pitch = r.i16() * 0.0055f, s.roll = r.i16() * 0.0055f;
    s.vx = r.i16() * 0.01f, s.vy = r.i16() * 0.01f, s.vz = r.i16() * 0.01f;
    s.turn = r.i16() * 0.01f, s.steer = r.i16() * 0.0001f;
    s.card = r.u16(), s.flags = r.u16() & 1023;
    if (!r.done() || std::fabs(s.vx) > 100.f || std::fabs(s.vy) > 100.f || std::fabs(s.vz) > 100.f || std::fabs(s.turn) > 300.f || std::fabs(s.steer) > 1.001f) return {};
    return s;
}

std::string write(const Card& c) {
    Writer w;
    begin(w, Kind::card), player(w, c.user);
    w.u16(c.number), w.str(c.file), w.str(clean_text(c.name, 60)), w.str(clean_text(c.paint, 60)), w.u64(c.print);
    const auto n = (std::min)(c.parts.size(), kParts);
    w.u8(static_cast<std::uint8_t>(n));
    for (std::size_t i = 0; i < n; ++i) {
        const auto& p = c.parts[i];
        for (const float v : {p.x, p.y, p.z}) w.i16(part_of(sound(v, -50.f, 50.f), 0.01f));
        for (const float v : {p.hx, p.hy, p.hz}) w.i16(part_of(sound(v, 0.01f, 30.f), 0.01f));
        w.i16(part_of(turned(p.turn), 0.0055f));
    }
    return std::move(w.b);
}
std::optional<Card> read_card(std::string_view b) {
    Reader r(b);
    Card c;
    if (!begins(r, Kind::card)) return {};
    c.user = player(r), c.number = r.u16();
    c.file = r.str(260);
    c.name = clean_text(r.str(240), 60), c.paint = clean_text(r.str(240), 60), c.print = r.u64();
    const std::size_t n = r.u8();
    if (!r.ok || n > kParts) return {};
    for (std::size_t i = 0; i < n && r.ok; ++i) {
        Part p;
        p.x = r.i16() * 0.01f, p.y = r.i16() * 0.01f, p.z = r.i16() * 0.01f;
        p.hx = r.i16() * 0.01f, p.hy = r.i16() * 0.01f, p.hz = r.i16() * 0.01f, p.turn = r.i16() * 0.0055f;
        if (std::fabs(p.x) > 50.f || std::fabs(p.y) > 50.f || std::fabs(p.z) > 50.f || p.hx <= 0.f || p.hy <= 0.f || p.hz <= 0.f || p.hx > 30.f || p.hy > 30.f || p.hz > 30.f) return {};
        c.parts.push_back(p);
    }
    if (!r.done()) return {};
    if (!c.file.empty()) { // ("": on foot, or nothing to compare)
        c.file = safe_rel(c.file, "Vehicles", {".bus", ".ovh"});
        if (c.file.empty()) return {};
    }
    return c;
}

std::string write(const World& o) {
    Writer w;
    begin(w, Kind::world);
    w.i16(o.year), w.u8(o.month), w.u8(o.day), w.f32(sound(o.hour, 0.f, 24.f)), w.f32(sound(o.speed, 0.f, 1000.f));
    w.u8(o.weather), w.u8(o.traffic ? 1 : 0), w.u32(o.names), w.u64(static_cast<std::uint64_t>(o.at));
    return std::move(w.b);
}
std::optional<World> read_world(std::string_view b) {
    Reader r(b);
    World o;
    if (!begins(r, Kind::world)) return {};
    o.year = r.i16(), o.month = r.u8(), o.day = r.u8(), o.hour = r.f32(0.f, 24.f), o.speed = r.f32(0.f, 1000.f);
    o.weather = r.u8();
    const int t = r.u8();
    o.traffic = t == 1, o.names = r.u32(), o.at = moment(r);
    if (!r.done() || o.year < 1900 || o.year > 2200 || o.month < 1 || o.month > 12 || o.day < 1 || o.day > 31 || o.weather > 15 || t > 1) return {};
    return o;
}

std::string write(const Cars& c) {
    Writer w;
    begin(w, Kind::cars);
    w.u32(c.seq), w.u32(c.names), w.u64(static_cast<std::uint64_t>(c.at)), w.i32(c.gx), w.i32(c.gy), w.u8(c.part), w.u8(c.parts);
    const auto n = (std::min)(c.cars.size(), kCarsAMessage);
    w.u8(static_cast<std::uint8_t>(n));
    for (std::size_t i = 0; i < n; ++i) {
        const auto& k = c.cars[i];
        w.u16(k.id), w.u16(k.model), w.u8(static_cast<std::uint8_t>(k.dx)), w.u8(static_cast<std::uint8_t>(k.dy));
        w.i16(part_of(sound(k.x, -1000.f, 1000.f), 0.04f)), w.i16(part_of(sound(k.y, -1000.f, 1000.f), 0.04f)); // (4 cm)
        w.f32(sound(k.z, -2000.f, 12000.f));
        w.i16(part_of(turned(k.heading), 0.0055f)), w.i16(part_of(sound(k.speed, -60.f, 90.f), 0.01f)), w.u8(k.flags);
    }
    return std::move(w.b);
}
std::optional<Cars> read_cars(std::string_view b) {
    Reader r(b);
    Cars c;
    if (b.size() > kDatagram || !begins(r, Kind::cars)) return {};
    c.seq = r.u32(), c.names = r.u32(), c.at = moment(r), c.gx = tile(r), c.gy = tile(r), c.part = r.u8(), c.parts = r.u8();
    const std::size_t n = r.u8();
    if (!r.ok || n > kCarsAMessage || c.parts < 1 || c.parts > 8 || c.part >= c.parts) return {};
    for (std::size_t i = 0; i < n; ++i) {
        Car k;
        k.id = r.u16(), k.model = r.u16(), k.dx = static_cast<std::int8_t>(r.u8()), k.dy = static_cast<std::int8_t>(r.u8());
        k.x = r.i16() * 0.04f, k.y = r.i16() * 0.04f, k.z = r.f32(-2000.f, 12000.f);
        k.heading = r.i16() * 0.0055f, k.speed = r.i16() * 0.01f, k.flags = r.u8() & 15;
        if (!r.ok || k.model >= kNames || k.speed < -60.f || k.speed > 90.01f) return {};
        c.cars.push_back(k);
    }
    return r.done() ? std::optional(std::move(c)) : std::nullopt;
}

std::string write(const CarNames& n) {
    Writer w;
    begin(w, Kind::car_names);
    w.u32(n.names);
    const auto k = (std::min)(n.files.size(), kNames);
    w.u16(static_cast<std::uint16_t>(k));
    for (std::size_t i = 0; i < k; ++i) w.str(w.b.size() + 300 * 1 < kSureMost - 2 * (k - i) ? std::string_view(n.files[i]).substr(0, 260) : std::string_view{});
    return std::move(w.b);
}
std::optional<CarNames> read_names(std::string_view b) {
    Reader r(b);
    CarNames n;
    if (!begins(r, Kind::car_names)) return {};
    n.names = r.u32();
    const std::size_t k = r.u16();
    if (!r.ok || k > kNames) return {};
    for (std::size_t i = 0; i < k && r.ok; ++i) n.files.push_back(safe_rel(r.str(260), "Vehicles", {".sco", ".bus", ".ovh"})); // (a bad one: "", and its place is kept)
    return r.done() ? std::optional(std::move(n)) : std::nullopt;
}

std::string write(const Ping& p, bool answer) {
    Writer w;
    begin(w, answer ? Kind::pong : Kind::ping);
    w.u64(static_cast<std::uint64_t>(p.mine));
    if (answer) w.u64(static_cast<std::uint64_t>(p.room));
    return std::move(w.b);
}
std::optional<Ping> read_ping(std::string_view b, bool answer) {
    Reader r(b);
    Ping p;
    if (!begins(r, answer ? Kind::pong : Kind::ping)) return {};
    p.mine = moment(r);
    if (answer) p.room = moment(r);
    return r.done() ? std::optional(p) : std::nullopt;
}

std::string write(const Health& h) {
    Writer w;
    begin(w, Kind::health), player(w, h.user);
    w.u16(h.ping), w.u8(h.loss), w.u8(h.direct ? 1 : 0);
    return std::move(w.b);
}
std::optional<Health> read_health(std::string_view b) {
    Reader r(b);
    Health h;
    if (!begins(r, Kind::health)) return {};
    h.user = player(r), h.ping = r.u16(), h.loss = r.u8();
    const int d = r.u8();
    h.direct = d == 1;
    return r.done() && h.loss <= 100 && d < 2 ? std::optional(h) : std::nullopt;
}

std::string seal(std::uint64_t key, std::string_view message) {
    Writer w;
    w.b.reserve(message.size() + 12);
    w.u32(kMark), w.u64(key);
    w.b += message;
    return std::move(w.b);
}
bool unseal(std::string_view d, std::uint64_t& key, std::string_view& message) {
    Reader r(d);
    if (d.size() < 13 || d.size() > kDatagram + 12 || r.u32() != kMark) return false;
    key = r.u64();
    message = d.substr(12);
    return r.ok && key != 0;
}

} // namespace omsi::online
