#pragma once
// The other players' vehicles without jumps: one clock for the room, and for each vehicle a short queue of where it was,
// shown a little in the past. Only arithmetic; no sockets, no editor. One's own vehicle never goes through here.
#include <cstdint>
#include <deque>

namespace omsi::online {

// The room's clock as a guest sees it. Each answer to a ping says what time it was there; the quickest answers of the last
// while are believed most, as they waited least on the way. It is corrected little by little: it never goes back.
class RoomClock {
public:
    void answered(double sent, double room, double now); // seconds: when it was asked (ours), what it says, when it came (ours)
    void host() { fixed_ = true; }                       // the host's own clock is the room's
    [[nodiscard]] bool ready() const { return fixed_ || n_ > 0; }
    [[nodiscard]] double at(double now);                 // the room's time
    [[nodiscard]] double ping() const { return ping_; }  // s, there and back (smoothed)

private:
    struct Try {
        double rtt = 0, offset = 0, when = 0;
    };
    std::deque<Try> tries_;
    bool fixed_ = false;
    int n_ = 0;
    double offset_ = 0, want_ = 0, last_ = 0, ping_ = 0;
};

// Where something is and how it goes. Metres of the map (x east, y north), degrees clockwise from north.
struct Moment {
    double at = 0; // s of the room
    double x = 0, y = 0, z = 0;
    double heading = 0, pitch = 0, roll = 0;
    double vx = 0, vy = 0, vz = 0, turn = 0; // m/s, degrees/s
};

class Track {
public:
    struct Limits {
        double least = 0.06, most = 0.60; // s it may be shown late
        double ahead = 0.25;              // s it is carried on with no news; then it is brought to a stop
        double brake = 0.35;              // ... over so long
        double jump = 12.0;               // m: an error bigger than this is not a correction: it was put elsewhere
        double mend = 0.18;               // s: how quickly an error fades
    };
    enum class How { none, between, ahead, held }; // between two it was told of; carried on; standing with no news

    Track() = default;
    explicit Track(const Limits& l) : lim_(l) {}
    // seq: to know the lost ones and to leave out the repeated. now: the room's clock when it came.
    bool push(std::uint32_t seq, const Moment& m, double now);
    How show(double now, Moment& out); // once a frame
    void clear();

    [[nodiscard]] double late() const { return delay_; }   // s behind the room's clock
    [[nodiscard]] double loss() const;                     // 0..1 of the last few seconds
    [[nodiscard]] double quiet(double now) const { return last_in_ < 0 ? 1e9 : now - last_in_; } // s without news
    [[nodiscard]] bool empty() const { return q_.empty(); }

private:
    struct Entry {
        std::uint32_t seq = 0;
        Moment m;
    };
    Moment between(const Entry& a, const Entry& b, double t) const;
    Moment after(const Moment& a, double dt) const;
    Limits lim_;
    std::deque<Entry> q_;
    std::deque<double> lates_;  // how late each came
    double gap_ = 0.05;         // s from one to the next, usually
    double delay_ = 0.12, want_ = 0.12;
    double last_in_ = -1, last_now_ = -1, shown_at_ = -1e18;
    std::uint32_t top_ = 0;     // the newest number
    std::uint64_t seen_ = 0;    // (bits: which of the last 64 came)
    int seen_n_ = 0;
    bool any_ = false, shown_ = false;
    Moment was_;                // as it was shown, and what is still to be put right
    double ex_ = 0, ey_ = 0, ez_ = 0, eh_ = 0, ep_ = 0, er_ = 0;
    How how_ = How::none;
    bool mended_ = false;
};

} // namespace omsi::online
