#include "omsi/online/chat.hpp"

#include <algorithm>

#include "omsi/online/wire.hpp"

namespace omsi::online {

std::string chat_text(std::string_view s) { return clean_text(s.substr(0, 4096), kChatLong, false); }
std::string chat_name(std::string_view s) {
    auto n = clean_text(s.substr(0, 512), kNameLong, false);
    return n.empty() ? "?" : n;
}
std::string chat_short(std::string_view s, std::size_t letters) {
    std::size_t i = 0, n = 0;
    while (i < s.size() && n < letters) {
        ++i, ++n;
        while (i < s.size() && (static_cast<unsigned char>(s[i]) & 0xC0) == 0x80) ++i;
    }
    return i >= s.size() ? std::string(s) : std::string(s.substr(0, i)) + "\xE2\x80\xA6";
}

double Often::wait(double now) const {
    const double have = last_ < 0 ? most_ : (std::min)(most_, have_ + (std::max)(0.0, now - last_) / every_);
    return have >= 1.0 ? 0.0 : (1.0 - have) * every_;
}
bool Often::may(double now) {
    have_ = last_ < 0 ? most_ : (std::min)(most_, have_ + (std::max)(0.0, now - last_) / every_);
    last_ = now;
    if (have_ < 1.0) return false;
    have_ -= 1.0;
    return true;
}

void Hush::set(const std::string& g, bool on) {
    if (!safe_id(g)) return;
    if (!on) who_.erase(g);
    else if (who_.size() < 2000) who_.insert(g);
}
std::string Hush::write() const {
    std::string s;
    for (const auto& g : who_) s += g + "\n";
    return s;
}
void Hush::read(std::string_view t) {
    who_.clear();
    while (!t.empty()) {
        const auto e = (std::min)(t.find('\n'), t.size());
        auto l = t.substr(0, e);
        if (!l.empty() && l.back() == '\r') l.remove_suffix(1);
        set(std::string(l), true);
        t.remove_prefix((std::min)(t.size(), e + 1));
    }
}

void Balloons::said(const std::string& channel, const std::string& name, const std::string& text, double now) {
    for (auto& b : q_) // (the same person again while theirs is up, or waits: the same balloon)
        if (b.channel == channel && b.name == name) {
            b.text = text, ++b.more;
            if (b.since > 0) b.since = now - 0.3;
            return;
        }
    if (q_.size() >= 6) q_.erase(q_.begin() + 1);
    q_.push_back({channel, name, text, 0, 0});
}
const Balloon* Balloons::now(double t) {
    while (!q_.empty() && q_.front().since > 0 && t - q_.front().since > kLong) q_.pop_front();
    if (q_.empty()) return nullptr;
    if (q_.front().since <= 0) q_.front().since = (std::max)(t, 1e-6);
    return &q_.front();
}
double Balloons::seen(double t) const {
    if (q_.empty() || q_.front().since <= 0) return 0.0;
    const double a = t - q_.front().since;
    return (std::clamp)((std::min)(a / 0.25, (kLong - a) / 0.35), 0.0, 1.0);
}
void Balloons::gone(const std::string& c) {
    std::erase_if(q_, [&](const Balloon& b) { return b.channel == c; });
}

} // namespace omsi::online
