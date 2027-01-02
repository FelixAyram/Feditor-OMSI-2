#pragma once
// What both ways share: how far it is, what was left out.

#include "omsi/ets2_map.hpp"
#include "ui/i18n.hpp"

#include <map>

namespace omsi::ets2 {

using ui::i18n::tr_lit;

struct Stopped {}; // thrown where the user cancelled

struct Job {
    Progress& pr;
    std::map<std::pair<std::string, std::string>, int> left_out;
    explicit Job(Progress& p) : pr(p) {}
    void stage(const char* s, float f) {
        check();
        std::lock_guard<std::mutex> lk(pr.mu);
        pr.stage = tr_lit(s);
        pr.frac = f;
    }
    void check() const {
        if (pr.cancel) throw Stopped{};
    }
    void note(std::string s) {
        std::lock_guard<std::mutex> lk(pr.mu);
        pr.notes.push_back(std::move(s));
    }
    void skip(const char* what, const char* why, int n = 1) {
        if (n > 0) left_out[{what, why}] += n;
    }
    // one thing, for the list beside the map
    std::map<std::pair<std::string, std::string>, int> replaced; // which one, why
    void replace(const std::string& name, const char* why) { ++replaced[{name, why}]; }
    void finish() {
        std::lock_guard<std::mutex> lk(pr.mu);
        for (const auto& [k, n] : left_out) pr.skipped.push_back({tr_lit(k.first.c_str()), tr_lit(k.second.c_str()), n});
    }
};

} // namespace omsi::ets2
