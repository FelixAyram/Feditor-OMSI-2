#pragma once
// Getting together: what an invitation's code says, the rooms one was in lately, what went wrong in plain words, trying
// again by itself, and not letting anybody guess a room's number. No sockets and no texts of the interface.
#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace omsi::online {

struct Code {
    enum class Is { empty, bad, half, direct, tunnel } is = Is::empty; // half: one is still typing it
    std::string text;   // as it is used
    std::string host;   // direct: the address it carries; tunnel: the name
    std::uint16_t port = 0;
    std::uint32_t secret = 0;
    bool nearby = false; // direct: an address of a home network, a VPN or this computer, not of the internet
};
// From whatever was pasted: spaces, line ends, small letters, and the sentence it came in.
[[nodiscard]] Code read_code(std::string_view pasted);
[[nodiscard]] bool near_address(std::string_view ipv4);
[[nodiscard]] std::string hide_address(std::string_view ipv4); // "81.44.x.x": to be shown on a screen that others may be seeing

struct Recent {
    std::string code, name, map; // whose room, and its map
    std::int64_t when = 0;       // unix seconds
    bool mine = false;
};
class Recents {
public:
    void add(Recent r); // the newest first; the same host once; at most 12
    void forget(std::size_t i);
    [[nodiscard]] const std::vector<Recent>& all() const { return v_; }
    void load(const std::filesystem::path& f);
    bool save(const std::filesystem::path& f) const;

private:
    std::vector<Recent> v_;
};

// What went wrong, for the window to say it (mod_online_lobby)
enum class Trouble { none, bad_code, no_answer, refused, old_code, full, other_version, too_many_tries, kicked, host_left, lost, port_taken, taken };
// What the room said (its own words in any version) or the system's error
[[nodiscard]] Trouble trouble_of_reject(std::string_view why_code);
[[nodiscard]] const char* trouble_code(Trouble t); // what a host sends: "full", "code", "version"...
[[nodiscard]] bool worth_again(Trouble t);          // would it be any use to try again by oneself?

// Trying again by itself: 1, 2, 4, 8, 15, 15... s, for three minutes
class Again {
public:
    void lost(double now);            // the connection went
    void stop() { on_ = false; }      // it is back, or the person had enough
    [[nodiscard]] bool on() const { return on_; }
    [[nodiscard]] bool due(double now);  // now is the time (once)
    void failed(double now);          // that try did not go well
    [[nodiscard]] double next(double now) const; // s until the next
    [[nodiscard]] int tries() const { return n_; }
    static constexpr double kGiveUp = 180.0;

private:
    bool on_ = false, out_ = false;
    int n_ = 0;
    double since_ = 0, next_ = 0;
};

// Who tries numbers that are not the room's is not heard for a while, by address
class Gate {
public:
    void wrong(const std::string& address, double now);
    [[nodiscard]] bool shut(const std::string& address, double now);

private:
    struct Tries {
        int n = 0;
        double since = 0;
    };
    std::map<std::string, Tries> who_;
};

} // namespace omsi::online
