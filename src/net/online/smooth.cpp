#include "omsi/online/smooth.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <vector>

namespace omsi::online {
namespace {
double turn_to(double a) { return std::remainder(a, 360.0); } // -180..180
bool finite(const Moment& m) {
    for (const double v : {m.at, m.x, m.y, m.z, m.heading, m.pitch, m.roll, m.vx, m.vy, m.vz, m.turn})
        if (!std::isfinite(v)) return false;
    return true;
}
} // namespace

void RoomClock::answered(double sent, double room, double now) {
    const double rtt = now - sent;
    if (fixed_ || !std::isfinite(room) || !(rtt >= 0.0) || rtt > 5.0) return;
    ping_ = n_ == 0 ? rtt : ping_ + (rtt - ping_) * 0.2;
    tries_.push_back({rtt, room + rtt * 0.5 - now, now});
    while (tries_.size() > 24 || (tries_.size() > 1 && now - tries_.front().when > 40.0)) tries_.pop_front();
    // the middle one of the quickest quarter
    std::vector<Try> v(tries_.begin(), tries_.end());
    std::sort(v.begin(), v.end(), [](const Try& a, const Try& b) { return a.rtt < b.rtt; });
    v.resize((std::max)(std::size_t{1}, v.size() / 4));
    std::sort(v.begin(), v.end(), [](const Try& a, const Try& b) { return a.offset < b.offset; });
    want_ = v[v.size() / 2].offset;
    if (n_++ == 0 || std::fabs(want_ - offset_) > 1.0) offset_ = want_, last_ = now; // (the first; or that computer's clock was not this one)
}

double RoomClock::at(double now) {
    if (fixed_) return now;
    const double dt = (std::max)(0.0, now - last_);
    last_ = (std::max)(last_, now);
    offset_ += (std::clamp)(want_ - offset_, -0.05 * dt, 0.05 * dt); // (5 % quicker or slower at the most)
    return now + offset_;
}

void Track::clear() {
    const Limits l = lim_;
    *this = Track(l);
}

bool Track::push(std::uint32_t seq, const Moment& m, double now) {
    if (!finite(m) || !std::isfinite(now)) return false;
    if (m.at > now + 1.5 || m.at < now - 5.0) return false; // (from another time: it cannot be of this vehicle now)
    if (any_) {
        const auto d = static_cast<std::int32_t>(seq - top_);
        if (d > 2000 || d < -2000) clear(); // (it began again)
        else if (d > 0) {
            seen_ = d >= 64 ? 1 : seen_ << d | 1;
            top_ = seq, seen_n_ = (std::min)(64, seen_n_ + d);
        } else {
            const auto bit = std::uint64_t{1} << (std::min)(63, -d);
            if (-d >= 64 || (seen_ & bit)) return false; // too old, or twice
            seen_ |= bit;
        }
    }
    if (!any_) any_ = true, top_ = seq, seen_ = 1, seen_n_ = 1;
    last_in_ = now;
    // its place in time
    auto it = q_.end();
    while (it != q_.begin() && std::prev(it)->m.at > m.at) --it;
    if (it != q_.begin() && std::prev(it)->m.at == m.at) return false;
    const bool newest = it == q_.end();
    if (newest && !q_.empty()) {
        const auto& b = q_.back();
        const double n = static_cast<double>(static_cast<std::int32_t>(seq - b.seq)), g = n > 0 ? (m.at - b.m.at) / n : 0.0;
        if (g > 0.005 && g < 0.5) gap_ += (g - gap_) * 0.1;
        if (std::hypot(m.x - b.m.x, m.y - b.m.y, m.z - b.m.z) > lim_.jump + 1.5 * (std::hypot(m.vx, m.vy) + std::hypot(b.m.vx, b.m.vy)) * 0.5 * (m.at - b.m.at)) {
            q_.clear(); // put elsewhere: nothing in between
            it = q_.end();
            shown_ = false;
        }
    }
    q_.insert(it, {seq, m});
    while (q_.size() > 64) q_.pop_front();
    // how late they come: enough for almost all of them, and for one to be missing
    lates_.push_back((std::max)(0.0, now - m.at));
    while (lates_.size() > 60) lates_.pop_front();
    std::vector<double> v(lates_.begin(), lates_.end());
    const auto nth = v.begin() + static_cast<std::ptrdiff_t>((v.size() * 95) / 100);
    std::nth_element(v.begin(), nth, v.end());
    want_ = (std::clamp)(*nth + gap_ * (loss() > 0.005 ? 2.0 : 1.15) + 0.005, lim_.least, lim_.most);
    if (lates_.size() < 4 && !shown_) delay_ = want_;
    return true;
}

double Track::loss() const {
    if (seen_n_ < 10) return 0.0;
    const auto of = seen_n_ >= 64 ? ~std::uint64_t{0} : (std::uint64_t{1} << seen_n_) - 1;
    return 1.0 - static_cast<double>(std::popcount(seen_ & of)) / seen_n_;
}

Moment Track::between(const Entry& p, const Entry& q, double t) const {
    const auto &a = p.m, &b = q.m;
    const double d = b.at - a.at, k = (std::clamp)((t - a.at) / d, 0.0, 1.0), k2 = k * k, k3 = k2 * k;
    // a smooth curve that leaves and arrives at the speeds told; straight if those do not go with the places
    const double h00 = 2 * k3 - 3 * k2 + 1, h10 = k3 - 2 * k2 + k, h01 = -2 * k3 + 3 * k2, h11 = k3 - k2;
    Moment o;
    o.at = t;
    const double way = std::hypot(b.x - a.x, b.y - a.y), told = (std::hypot(a.vx, a.vy) + std::hypot(b.vx, b.vy)) * 0.5 * d;
    const bool curve = std::fabs(way - told) < 0.5 + 0.5 * way;
    const auto go = [&](double x0, double v0, double x1, double v1) { return curve ? h00 * x0 + h10 * d * v0 + h01 * x1 + h11 * d * v1 : x0 + (x1 - x0) * k; };
    o.x = go(a.x, a.vx, b.x, b.vx), o.y = go(a.y, a.vy, b.y, b.vy), o.z = a.z + (b.z - a.z) * k;
    o.heading = a.heading + turn_to(b.heading - a.heading) * k;
    o.pitch = a.pitch + turn_to(b.pitch - a.pitch) * k, o.roll = a.roll + turn_to(b.roll - a.roll) * k;
    o.vx = a.vx + (b.vx - a.vx) * k, o.vy = a.vy + (b.vy - a.vy) * k, o.vz = a.vz + (b.vz - a.vz) * k, o.turn = a.turn + (b.turn - a.turn) * k;
    return o;
}

Moment Track::after(const Moment& a, double dt) const {
    // as it went for a moment, and from there on slower until it stands: never far from where it was last seen
    const double full = (std::min)(dt, lim_.ahead), rest = (std::clamp)(dt - lim_.ahead, 0.0, lim_.brake);
    const double s = full + rest - rest * rest / (2 * lim_.brake), slow = 1.0 - rest / lim_.brake;
    Moment o = a;
    o.at = a.at + dt;
    const double half = a.turn * s * 0.5 * 3.14159265358979 / 180.0, c = std::cos(half), n = std::sin(half);
    o.x += (a.vx * c + a.vy * n) * s, o.y += (a.vy * c - a.vx * n) * s; // (clockwise: the chord of its curve)
    o.z += (std::clamp)(a.vz, -3.0, 3.0) * s;
    o.heading += a.turn * s;
    o.vx *= slow, o.vy *= slow, o.vz *= slow, o.turn *= slow;
    return o;
}

Track::How Track::show(double now, Moment& out) {
    if (q_.empty() || !std::isfinite(now)) return How::none;
    const double dt = last_now_ < 0 ? 0.0 : (std::clamp)(now - last_now_, 0.0, 0.5);
    last_now_ = now;
    // late as is needed: more at once, less little by little
    delay_ += (std::clamp)(want_ - delay_, -0.03 * dt, 0.25 * dt);
    const double t = (std::max)(now - delay_, shown_at_); // (never back)
    while (q_.size() > 2 && q_[1].m.at <= t) q_.pop_front();
    Moment m;
    How how;
    if (q_.size() > 1 && t < q_.back().m.at) {
        std::size_t i = 0;
        while (i + 2 < q_.size() && q_[i + 1].m.at <= t) ++i;
        m = t <= q_[i].m.at ? q_[i].m : between(q_[i], q_[i + 1], t);
        how = How::between;
    } else {
        const auto& b = q_.back().m;
        const double d = (std::max)(0.0, t - b.at);
        m = after(b, d);
        how = t < b.at ? How::between : d <= lim_.ahead ? How::ahead : How::held;
    }
    if (shown_) {
        // what was being shown against what is known now: when news came after carrying it on, the difference fades
        if (how_ == How::ahead || how_ == How::held || mended_) {
            const double k = lim_.mend > 0 ? std::exp(-dt / lim_.mend) : 0.0;
            if (how == How::between && how_ != How::between) {
                const double go = t - shown_at_;
                ex_ = was_.x + was_.vx * go - m.x, ey_ = was_.y + was_.vy * go - m.y, ez_ = was_.z - m.z;
                eh_ = turn_to(was_.heading + was_.turn * go - m.heading), ep_ = turn_to(was_.pitch - m.pitch), er_ = turn_to(was_.roll - m.roll);
                if (std::hypot(ex_, ey_, ez_) > lim_.jump) ex_ = ey_ = ez_ = eh_ = ep_ = er_ = 0;
                mended_ = true;
            } else {
                ex_ *= k, ey_ *= k, ez_ *= k, eh_ *= k, ep_ *= k, er_ *= k;
                if (std::hypot(ex_, ey_, ez_) < 1e-3 && std::fabs(eh_) < 1e-2) mended_ = false, ex_ = ey_ = ez_ = eh_ = ep_ = er_ = 0;
            }
        }
    } else ex_ = ey_ = ez_ = eh_ = ep_ = er_ = 0, mended_ = false;
    m.x += ex_, m.y += ey_, m.z += ez_, m.heading = turn_to(m.heading + eh_), m.pitch += ep_, m.roll += er_;
    was_ = m, how_ = how, shown_ = true, shown_at_ = t;
    out = m;
    return how;
}

} // namespace omsi::online
