#pragma once
// The room's talk: how long and how often one may write, whom one does not want to read, and what the phone has to show.
// The lines themselves are kept by the session (omsi/coop_session.hpp); nothing here knows of it.
#include <cstdint>
#include <deque>
#include <map>
#include <set>
#include <string>
#include <string_view>

namespace omsi::online {

constexpr std::size_t kChatLong = 300; // letters
constexpr std::size_t kNameLong = 32;

[[nodiscard]] std::string chat_text(std::string_view s);              // as it is sent and shown ("": nothing is left)
[[nodiscard]] std::string chat_name(std::string_view s);              // of a player ("?" if nothing is left)
[[nodiscard]] std::string chat_short(std::string_view s, std::size_t letters); // for the notice: cut with "…"

class Often { // so many at once, and one more every so often
public:
    explicit Often(double most = 5.0, double every = 1.5) : most_(most), every_(every), have_(most) {}
    [[nodiscard]] bool may(double now); // (and it counts)
    [[nodiscard]] double wait(double now) const; // s until the next one may go

private:
    double most_, every_, have_, last_ = -1;
};

class Hush { // those who are not read: on this computer only, by who they are and not by their name
public:
    void set(const std::string& guid, bool on);
    [[nodiscard]] bool has(const std::string& guid) const { return who_.count(guid) != 0; }
    [[nodiscard]] std::string write() const;  // a line each
    void read(std::string_view text);

private:
    std::set<std::string> who_;
};

// What the phone shows over everything, also while it is put away: the last ones, each for a few seconds.
struct Balloon {
    std::string channel, name, text;
    double since = 0;
    int more = 0; // of the same person since
};
class Balloons {
public:
    void said(const std::string& channel, const std::string& name, const std::string& text, double now);
    [[nodiscard]] const Balloon* now(double t); // the one to show, or null
    [[nodiscard]] double seen(double t) const;   // 0..1: how far in it is
    void gone(const std::string& channel);       // that talk was opened
    static constexpr double kLong = 5.0;

private:
    std::deque<Balloon> q_;
};

} // namespace omsi::online
