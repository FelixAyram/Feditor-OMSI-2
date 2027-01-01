#include "omsi/online/play.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace omsi::online {
namespace {
std::int64_t ms(double s) { return static_cast<std::int64_t>(std::llround(s * 1000.0)); }
constexpr int kSlotState = 0, kSlotCars = 100, kSlotPing = 200; // (+ the player, + the part)
std::string hello() {
    Writer w;
    w.u8(static_cast<std::uint8_t>(Kind::hello)), w.u8(kPlayVersion), w.u16(0);
    return std::move(w.b);
}
} // namespace

void Play::start(bool host, int me, double now) {
    const auto p = place_;
    auto* const w = with_;
    Card c = card_;
    const bool has = has_card_;
    *this = Play();
    place_ = p, with_ = w;
    on_ = true, host_ = host, me_ = me;
    card_ = std::move(c), has_card_ = has, card_.user = me;
    if (host) clock_.host();
    else joined(0, now);
}
void Play::stop() {
    const auto p = place_;
    auto* const w = with_;
    Card c = card_;
    const bool has = has_card_;
    *this = Play();
    place_ = p, with_ = w, card_ = std::move(c), has_card_ = has;
}

void Play::joined(int id, double now) {
    if (!on_ || id == me_ || id < 0 || id >= kPlayers) return;
    auto& p = players_[id];
    p = Player{};
    p.id = id, p.since = now;
    often_[id] = Often(20.0, 0.5);
    send(id, true, 0, hello());
    if (has_card_) send(id, true, 0, write(card_));
    if (!host_) return;
    if (has_world_) send(id, true, 0, write(world_));
    if (!names_.files.empty()) send(id, true, 0, write(names_));
    for (const auto& [o, q] : players_)
        if (o != id && q.has_card) send(id, true, 0, write(q.card));
}
void Play::left(int id) { players_.erase(id), often_.erase(id); }

void Play::everyone(bool sure, int slot, const std::string& data, int but) {
    for (const auto& [id, p] : players_) {
        if (id == but || (!host_ && id != 0)) continue;
        if (!sure && !p.plays) continue; // (one of before would not know what it is)
        send(id, sure, slot, data);
    }
}

void Play::where(std::int32_t gx, std::int32_t gy, float x, float y, double& mx, double& my) const {
    if (place_) place_(with_, gx, gy, x, y, mx, my);
    else mx = gx * 300.0 + x, my = gy * 300.0 + y;
}

void Play::put(Player& p, const State& s, double now) {
    Moment m;
    m.at = static_cast<double>(s.at) / 1000.0;
    where(s.gx, s.gy, s.x, s.y, m.x, m.y);
    m.z = s.z, m.heading = s.heading, m.pitch = s.pitch, m.roll = s.roll, m.vx = s.vx, m.vy = s.vy, m.vz = s.vz, m.turn = s.turn;
    const bool newer = !p.has_state || static_cast<std::int32_t>(s.seq - p.last.seq) > 0 || p.track.quiet(clock_.at(now)) > 5.0;
    if (p.has_state && newer && (s.flags & State::driving) != (p.last.flags & State::driving)) p.track.clear(); // (in and out of the vehicle)
    if (!p.track.push(s.seq, m, clock_.at(now))) return;
    if (newer) p.last = s, p.has_state = true;
}

bool Play::receive(int from, std::string_view b, double now) {
    const auto no = [&] { return ++dropped, false; };
    if (!on_ || b.size() > kSureMost) return no();
    const auto it = players_.find(from);
    if (it == players_.end() || (!host_ && from != 0)) return no();
    auto& p = it->second;
    const auto k = kind_of(b);
    if (!k) return no();
    switch (*k) {
    case Kind::hello: {
        Reader r(b);
        r.u8();
        const int v = r.u8();
        if (!r.ok || v < 1) return no(); // (a newer one may say more after it)
        p.plays = v == kPlayVersion;
        return true;
    }
    case Kind::ping: {
        const auto q = host_ ? read_ping(b, false) : std::nullopt;
        if (!q) return no();
        send(from, false, kSlotPing, write(Ping{q->mine, ms(now)}, true));
        return true;
    }
    case Kind::pong: {
        const auto q = host_ ? std::nullopt : read_ping(b, true);
        if (!q) return no();
        clock_.answered(static_cast<double>(q->mine) / 1000.0, static_cast<double>(q->room) / 1000.0, now);
        return true;
    }
    case Kind::state: {
        auto s = read_state(b);
        if (!s) return no();
        if (host_) { // (whose it is, says the connection; the hour it was, within reason)
            s->user = from;
            if (std::fabs(static_cast<double>(s->at) / 1000.0 - now) > 5.0) return no();
            const auto data = write(*s);
            for (const auto& [id, o] : players_)
                if (id != from && o.plays) send(id, false, kSlotState + from, data);
        } else if (s->user == me_) return no();
        if (!host_ && !clock_.ready()) return true; // (not yet known what hour it is there)
        auto& who = players_[s->user];
        if (who.id < 0) who.id = s->user, who.since = now, who.plays = true;
        put(who, *s, now);
        return true;
    }
    case Kind::card: {
        auto c = read_card(b);
        if (!c) return no();
        if (host_) {
            if (!often_[from].may(now)) return no();
            c->user = from;
            everyone(true, 0, write(*c), from);
        } else if (c->user == me_) return no();
        auto& who = players_[c->user];
        if (who.id < 0) who.id = c->user, who.since = now, who.plays = true;
        who.card = std::move(*c), who.has_card = true;
        return true;
    }
    case Kind::health: {
        auto h = read_health(b);
        if (!h) return no();
        if (host_) {
            if (!often_[from].may(now)) return no();
            h->user = from;
            everyone(true, 0, write(*h), from);
        } else if (h->user == me_) return no();
        if (const auto w = players_.find(h->user); w != players_.end()) w->second.health = *h;
        return true;
    }
    case Kind::world: {
        const auto w = host_ ? std::nullopt : read_world(b); // (only the host's word)
        if (!w) return no();
        world_ = *w, has_world_ = true;
        if (!world_.traffic) cars_.clear();
        return true;
    }
    case Kind::car_names: {
        auto n = host_ ? std::nullopt : read_names(b);
        if (!n) return no();
        names_ = std::move(*n), cars_.clear();
        return true;
    }
    case Kind::cars: {
        const auto c = host_ ? std::nullopt : read_cars(b);
        if (!c || !clock_.ready()) return no();
        if (c->names != names_.names) return true; // (their names are still to come)
        for (const auto& q : c->cars) {
            if (q.model >= names_.files.size()) continue;
            auto& s = cars_[q.id];
            if (s.model != q.model) s.track.clear();
            s.model = q.model, s.flags = q.flags, s.gx = c->gx + q.dx, s.gy = c->gy + q.dy;
            Moment m;
            m.at = static_cast<double>(c->at) / 1000.0;
            where(s.gx, s.gy, q.x, q.y, m.x, m.y);
            const double a = q.heading * 3.14159265358979 / 180.0;
            m.z = q.z, m.heading = q.heading, m.vx = std::sin(a) * q.speed, m.vy = std::cos(a) * q.speed;
            s.track.push(c->seq, m, clock_.at(now));
        }
        if (cars_.size() > 1000) cars_.clear();
        return true;
    }
    }
    return no();
}

void Play::tick(double now) {
    if (!on_) return;
    if (!host_) {
        if (now - sent_ping_ > (pings_ < 8 ? 0.2 : 1.0)) {
            sent_ping_ = now, ++pings_;
            send(0, false, kSlotPing, write(Ping{ms(now), 0}, false));
        }
        const double t = clock_.ready() ? clock_.at(now) : 0;
        std::erase_if(cars_, [&](const auto& c) { return c.second.track.quiet(t) > 2.0; });
        my_health_.ping = static_cast<std::uint16_t>((std::min)(60000.0, clock_.ping() * 1000.0));
    }
    if (now - sent_health_ > 3.0) {
        sent_health_ = now;
        double loss = 0;
        int n = 0;
        for (const auto& [id, p] : players_)
            if (p.has_state && p.track.quiet(clock_.at(now)) < 3.0) loss += p.track.loss(), ++n;
        my_health_.loss = static_cast<std::uint8_t>(n ? std::lround(100.0 * loss / n) : 0);
        my_health_.user = me_;
        everyone(true, 0, write(my_health_));
    }
}

std::vector<Out> Play::take() { return std::exchange(out_, {}); }

void Play::mine(State s, double now) {
    if (!on_ || (!host_ && !clock_.ready())) return;
    // what is new: at once if something else than going on happened
    const bool moves = std::hypot(s.vx, s.vy, s.vz) > 0.02f || std::fabs(s.turn) > 0.1f;
    const bool other = s.flags != was_.flags || s.card != was_.card || std::fabs(s.x - was_.x) + std::fabs(s.y - was_.y) + std::fabs(s.z - was_.z) > 0.05f || s.gx != was_.gx || s.gy != was_.gy || std::fabs(s.heading - was_.heading) > 0.3f;
    const double every = moves || other ? 0.05 : 0.5;
    if (now - sent_state_ < every - 0.002) return;
    sent_state_ = now - sent_state_ < 2 * every ? sent_state_ + every : now; // (20 a second whatever the frames are)
    s.user = me_, s.seq = ++seq_, s.at = ms(clock_.at(now)), s.card = card_.number;
    was_ = s;
    everyone(false, kSlotState + me_, write(s));
}

void Play::my_card(Card c) {
    c.user = me_, c.number = static_cast<std::uint16_t>(card_.number + 1);
    card_ = std::move(c), has_card_ = true;
    if (on_) everyone(true, 0, write(card_));
}

void Play::set_world(const World& w, double now) {
    if (!on_ || !host_) return;
    const bool other = !has_world_ || w.weather != world_.weather || w.traffic != world_.traffic || w.speed != world_.speed || w.day != world_.day || w.month != world_.month || w.year != world_.year ||
                       std::fabs(std::remainder(w.hour - hour_now(now), 24.f)) > 0.01f;
    if (!other && now - sent_world_ < 10.0) return;
    if (other && now - sent_world_ < 0.25) return; // (somebody is dragging the hour)
    world_ = w, has_world_ = true, world_.names = names_.names, world_.at = ms(now), sent_world_ = now;
    everyone(true, 0, write(world_));
}
float Play::hour_now(double now) {
    if (!has_world_) return 12.f;
    const double h = world_.hour + (clock_.at(now) - static_cast<double>(world_.at) / 1000.0) * world_.speed / 3600.0;
    return static_cast<float>(h - std::floor(h / 24.0) * 24.0);
}

void Play::set_names(std::vector<std::string> files) {
    if (!on_ || !host_) return;
    if (files.size() > kNames) files.resize(kNames);
    if (files == names_.files) return;
    names_.files = std::move(files), ++names_.names;
    everyone(true, 0, write(names_));
}
void Play::set_cars(int to, std::int32_t gx, std::int32_t gy, const std::vector<Car>& all, double now) {
    if (!on_ || !host_) return;
    const auto it = players_.find(to);
    if (it == players_.end() || !it->second.plays) return;
    Cars c;
    c.seq = ++cars_seq_, c.names = names_.names, c.at = ms(now), c.gx = gx, c.gy = gy;
    const std::size_t n = (std::min)(all.size(), kCarsAMessage * 3);
    c.parts = static_cast<std::uint8_t>((std::max)(std::size_t{1}, (n + kCarsAMessage - 1) / kCarsAMessage));
    for (std::size_t i = 0; i < n; i += kCarsAMessage, ++c.part) {
        c.cars.assign(all.begin() + static_cast<std::ptrdiff_t>(i), all.begin() + static_cast<std::ptrdiff_t>((std::min)(n, i + kCarsAMessage)));
        send(to, false, kSlotCars + c.part, write(c));
    }
}

// ---- OutQueue ----
OutQueue& OutQueue::operator+=(std::string f) {
    bytes_ += f.size();
    if (!f.empty()) sure_.push_back(std::move(f));
    return *this;
}
void OutQueue::quick(int slot, std::string f) {
    auto& q = quick_[slot];
    bytes_ = bytes_ - q.size() + f.size();
    q = std::move(f);
}
std::string_view OutQueue::front() {
    if (now_.empty()) {
        at_ = 0;
        if (!quick_.empty()) now_ = std::move(quick_.begin()->second), quick_.erase(quick_.begin());
        else if (next_ < sure_.size()) {
            now_ = std::move(sure_[next_++]);
            if (next_ == sure_.size()) sure_.clear(), next_ = 0;
            else if (next_ > 1024) sure_.erase(sure_.begin(), sure_.begin() + static_cast<std::ptrdiff_t>(next_)), next_ = 0;
        }
    }
    return std::string_view(now_).substr(at_);
}
void OutQueue::sent(std::size_t n) {
    n = (std::min)(n, now_.size() - at_);
    at_ += n, bytes_ -= n;
    if (at_ >= now_.size()) now_.clear(), at_ = 0;
}
void OutQueue::clear() { now_.clear(), sure_.clear(), quick_.clear(), at_ = next_ = bytes_ = 0; }

} // namespace omsi::online
