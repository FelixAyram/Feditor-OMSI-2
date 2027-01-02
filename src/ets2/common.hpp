#pragma once
// What every part of the ETS2 converter uses: a reader that never leaves its bytes, a writer, vectors, and the game's
// "tokens" (up to 12 letters in a u64). Plain C++20: no Windows, nothing of Feditor's windows.

#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace omsi::ets2 {

using u8 = std::uint8_t;
using u16 = std::uint16_t;
using u32 = std::uint32_t;
using u64 = std::uint64_t;
using i16 = std::int16_t;
using i32 = std::int32_t;
using i64 = std::int64_t;

struct V3 {
    double x = 0, y = 0, z = 0;
    V3 operator+(const V3& o) const { return {x + o.x, y + o.y, z + o.z}; }
    V3 operator-(const V3& o) const { return {x - o.x, y - o.y, z - o.z}; }
    V3 operator*(double k) const { return {x * k, y * k, z * k}; }
};
inline double dot(const V3& a, const V3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline V3 cross(const V3& a, const V3& b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline double length(const V3& a) { return std::sqrt(dot(a, a)); }
inline V3 unit(const V3& a) {
    const double l = length(a);
    return l > 1e-12 ? a * (1.0 / l) : V3{0, 0, 0};
}

struct Quat {
    double w = 1, x = 0, y = 0, z = 0;
    Quat operator*(const Quat& o) const { // o first
        return {w * o.w - x * o.x - y * o.y - z * o.z, w * o.x + x * o.w + y * o.z - z * o.y, w * o.y - x * o.z + y * o.w + z * o.x, w * o.z + x * o.y - y * o.x + z * o.w};
    }
    [[nodiscard]] Quat back() const { return {w, -x, -y, -z}; }
    [[nodiscard]] V3 rotate(const V3& v) const {
        const V3 q{x, y, z};
        const V3 t = cross(q, v) * 2.0;
        return v + t * w + cross(q, t);
    }
};
inline constexpr double kPi = 3.14159265358979323846;

// Turned round the vertical (yaw, to the left as seen from above), then tipped up (pitch): the game looks along -z.
inline Quat quat_yaw_pitch(double yaw, double pitch) {
    const double cy = std::cos(yaw / 2), sy = std::sin(yaw / 2), cp = std::cos(pitch / 2), sp = std::sin(pitch / 2);
    return {cy * cp, cy * sp, sy * cp, -sy * sp};
}
inline Quat quat_along(const V3& d) {
    return quat_yaw_pitch(std::atan2(-d.z, d.x) - kPi / 2, std::atan2(d.y, std::hypot(d.x, d.z)));
}

class Reader {
public:
    Reader(const void* p, std::size_t n) : p_(static_cast<const u8*>(p)), n_(n) {}
    explicit Reader(const std::string& s) : Reader(s.data(), s.size()) {}
    template <class T>
    T get() {
        need(sizeof(T));
        T v;
        std::memcpy(&v, p_ + at_, sizeof v);
        at_ += sizeof v;
        return v;
    }
    V3 f3() {
        const float a = get<float>(), b = get<float>(), c = get<float>();
        return {a, b, c};
    }
    std::string text() { // u64 length + bytes
        const u64 n = get<u64>();
        need(n);
        std::string s(reinterpret_cast<const char*>(p_ + at_), static_cast<std::size_t>(n));
        at_ += static_cast<std::size_t>(n);
        return s;
    }
    void skip(u64 n) {
        need(n);
        at_ += static_cast<std::size_t>(n);
    }
    // a u32 that says how many things of at least `each` bytes follow: never more than there is room for
    u32 count(std::size_t each) {
        const u32 n = get<u32>();
        if (static_cast<u64>(n) * each > n_ - at_) throw std::runtime_error("count past the end");
        return n;
    }
    void seek(u64 to) {
        if (to > n_) throw std::runtime_error("seek past the end");
        at_ = static_cast<std::size_t>(to);
    }
    [[nodiscard]] std::size_t at() const { return at_; }
    [[nodiscard]] std::size_t left() const { return n_ - at_; }
    [[nodiscard]] std::size_t size() const { return n_; }

private:
    void need(u64 n) const {
        if (n > n_ - at_) throw std::runtime_error("read past the end");
    }
    const u8* p_;
    std::size_t n_, at_ = 0;
};

class Writer {
public:
    std::string out;
    template <class T>
    void put(T v) {
        out.append(reinterpret_cast<const char*>(&v), sizeof v);
    }
    void f(double v) { put(static_cast<float>(v)); }
    void f3(const V3& v) {
        f(v.x);
        f(v.y);
        f(v.z);
    }
    void zeros(std::size_t n) { out.append(n, '\0'); }
};

// ---- tokens: base 38, the first letter in the lowest digit
inline u64 token(std::string_view s) {
    u64 v = 0;
    if (s.size() > 12) throw std::invalid_argument("token too long");
    for (std::size_t i = s.size(); i-- > 0;) {
        const char c = s[i];
        u64 d = 0;
        if (c >= '0' && c <= '9') d = static_cast<u64>(c - '0') + 1;
        else if (c >= 'a' && c <= 'z') d = static_cast<u64>(c - 'a') + 11;
        else if (c >= 'A' && c <= 'Z') d = static_cast<u64>(c - 'A') + 11;
        else if (c == '_') d = 37;
        else throw std::invalid_argument("letter a token cannot hold");
        v = v * 38 + d;
    }
    return v;
}
inline std::string token_text(u64 v) {
    static constexpr char k[] = "\0" "0123456789abcdefghijklmnopqrstuvwxyz_";
    std::string s;
    for (; v && s.size() < 13; v /= 38) s += k[v % 38] ? k[v % 38] : '?';
    return s;
}

inline std::string lower(std::string s) {
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
    return s;
}

} // namespace omsi::ets2
