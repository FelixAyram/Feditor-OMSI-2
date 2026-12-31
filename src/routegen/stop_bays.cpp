#include "routegen/stop_bays.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <numeric>
#include <set>

namespace omsi::routegen {

std::string bay_key(const std::string& ref, const std::string& to, const std::string& stop) {
    std::string k = ref + '|' + to + '|' + stop;
    for (char& c : k)
        if (c == '\n' || c == '\r' || c == '\t') c = ' ';
    return k;
}

bool bay_before(const std::string& a, const std::string& b) {
    const auto digit = [](char c) { return std::isdigit(static_cast<unsigned char>(c)) != 0; };
    std::size_t i = 0, j = 0;
    while (i < a.size() && j < b.size()) {
        if (digit(a[i]) && digit(b[j])) {
            while (i < a.size() && a[i] == '0') ++i;
            while (j < b.size() && b[j] == '0') ++j;
            std::size_t p = i, q = j;
            while (p < a.size() && digit(a[p])) ++p;
            while (q < b.size() && digit(b[q])) ++q;
            if (p - i != q - j) return p - i < q - j;
            if (const int c = a.compare(i, p - i, b, j, q - j); c != 0) return c < 0;
            i = p, j = q;
        } else {
            if (a[i] != b[j]) return static_cast<unsigned char>(a[i]) < static_cast<unsigned char>(b[j]);
            ++i, ++j;
        }
    }
    return a.size() - i < b.size() - j;
}

std::vector<int> seat_bays(std::size_t bays, const std::vector<double>& places) {
    if (places.empty()) return {};
    std::vector<int> near_(places.size());
    std::iota(near_.begin(), near_.end(), 0);
    std::stable_sort(near_.begin(), near_.end(), [&](int a, int b) { return std::fabs(places[static_cast<std::size_t>(a)]) < std::fabs(places[static_cast<std::size_t>(b)]); });
    near_.resize((std::min)(bays, near_.size()));
    std::sort(near_.begin(), near_.end(), [&](int a, int b) { return places[static_cast<std::size_t>(a)] < places[static_cast<std::size_t>(b)]; });
    std::vector<int> out;
    for (std::size_t i = 0; i < bays; ++i) out.push_back(near_[i * near_.size() / bays]);
    return out;
}

std::map<std::string, std::string> number_bays(const std::vector<BayCall>& begins, const std::map<std::string, std::string>& have) {
    std::map<std::string, std::string> out;
    std::vector<char> done(begins.size(), 0);
    for (std::size_t i = 0; i < begins.size(); ++i) {
        if (done[i]) continue;
        std::vector<std::string> keys, free;
        std::set<std::string> taken;
        for (std::size_t k = i; k < begins.size(); ++k) {
            const auto& b = begins[k];
            if (done[k] || b.stop != begins[i].stop || std::hypot(b.x - begins[i].x, b.y - begins[i].y) > 40) continue;
            done[k] = 1;
            auto key = bay_key(b.ref, b.to, b.stop);
            if (std::find(keys.begin(), keys.end(), key) != keys.end()) continue;
            if (const auto h = have.find(key); h != have.end()) taken.insert(h->second);
            else free.push_back(key);
            keys.push_back(std::move(key));
        }
        if (keys.size() < 2) continue;
        int n = 1;
        for (const auto& k : free) {
            while (taken.count(std::to_string(n))) ++n;
            out[k] = std::to_string(n++);
        }
    }
    return out;
}

} // namespace omsi::routegen
