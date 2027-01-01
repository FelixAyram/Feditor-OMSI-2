#pragma once
// Playing together: who is where, which vehicle each has, the hour and the weather, the host's traffic. Everybody talks
// only to the host, who says it on to the others. It is given the messages that came and gives those to be sent; how they
// travel is the session's (omsi/coop_session.hpp): by UDP when it gets through, by the room's own connection when not.
//   The host rules what is shared. Money, work and level are nobody else's: they are not even told.
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "omsi/online/chat.hpp"
#include "omsi/online/smooth.hpp"
#include "omsi/online/wire.hpp"

namespace omsi::online {

struct Out {
    int to = 0;        // a player's number
    bool sure = false; // it has to arrive, in order; if not, a newer one makes it worthless
    int slot = 0;      // (of those that need not) one of the same slot takes the place of one still waiting
    std::string data;
};

struct Player {
    int id = -1;
    bool plays = false;    // it is of this version: it can do all this
    Card card;             // its vehicle now
    bool has_card = false;
    State last;            // as it came: flags, steering
    bool has_state = false;
    Track track;
    Health health;
    double since = 0;
};

class Play {
public:
    void start(bool host, int me, double now);
    void stop();
    [[nodiscard]] bool on() const { return on_; }
    [[nodiscard]] bool host() const { return host_; }
    void joined(int id, double now); // (the host: of each guest; a guest: of the host alone)
    void left(int id);

    // from: who that connection is. What is wrong, or not theirs to say, is thrown away. false: it was.
    bool receive(int from, std::string_view message, double now);
    void tick(double now);
    [[nodiscard]] std::vector<Out> take();

    // one's own: as often as one likes, it goes when it is due (20 a second moving, 2 standing)
    void mine(State s, double now);
    void my_card(Card c);             // another vehicle; number is set here
    void my_health(const Health& h) { my_health_ = h; }

    // the host's
    void set_world(const World& w, double now);
    void set_cars(int to, std::int32_t gx, std::int32_t gy, const std::vector<Car>& cars, double now);
    void set_names(std::vector<std::string> files);
    [[nodiscard]] const CarNames& names() const { return names_; }

    // what there is to show
    [[nodiscard]] double room_time(double now) { return clock_.at(now); }
    [[nodiscard]] double ping() const { return clock_.ping(); }
    [[nodiscard]] std::map<int, Player>& players() { return players_; }
    [[nodiscard]] const World* world() const { return has_world_ ? &world_ : nullptr; }
    [[nodiscard]] float hour_now(double now);   // the host's hour, gone on since it was told
    struct Seen {
        std::uint16_t model = 0;
        std::uint8_t flags = 0;
        Track track;
        std::int32_t gx = 0, gy = 0;
    };
    [[nodiscard]] std::map<std::uint16_t, Seen>& cars() { return cars_; } // a guest's: track's places are the tile's + Place
    // Metres of the map for a place in a tile: the editor knows how wide its tiles are. Set before anything is received.
    std::uint64_t dropped = 0; // messages thrown away
    using Place = void (*)(void* with, std::int32_t gx, std::int32_t gy, float x, float y, double& mx, double& my);
    void places(Place p, void* with) { place_ = p, with_ = with; }

private:
    void send(int to, bool sure, int slot, std::string data) { out_.push_back({to, sure, slot, std::move(data)}); }
    void everyone(bool sure, int slot, const std::string& data, int but = -1);
    void put(Player& p, const State& s, double now);
    void where(std::int32_t gx, std::int32_t gy, float x, float y, double& mx, double& my) const;

    bool on_ = false, host_ = false;
    int me_ = 0;
    RoomClock clock_;
    std::map<int, Player> players_;
    std::vector<Out> out_;
    std::map<int, Often> often_; // (the host: of what must arrive, how much each may ask to be said on)
    std::uint32_t seq_ = 0, cars_seq_ = 0;
    double sent_state_ = -1, sent_ping_ = -1, sent_world_ = -1, sent_health_ = -1;
    int pings_ = 0;
    State was_;
    Card card_;
    bool has_card_ = false;
    Health my_health_;
    World world_;
    bool has_world_ = false;
    CarNames names_;
    std::map<std::uint16_t, Seen> cars_;
    Place place_ = nullptr;
    void* with_ = nullptr;
};

// What waits to go out on a connection that keeps the order. What must arrive keeps it; what need not goes before it, and
// only the newest of each slot is kept: a big file on its way, or a slow line, does not make a vehicle late.
class OutQueue {
public:
    OutQueue& operator+=(std::string frame);          // must arrive
    OutQueue& operator=(std::string frame) { clear(); return *this += std::move(frame); }
    void quick(int slot, std::string frame);           // the newest is enough
    [[nodiscard]] bool empty() const { return now_.empty() && sure_.empty() && quick_.empty(); }
    [[nodiscard]] std::size_t size() const { return bytes_; } // all that waits
    [[nodiscard]] std::string_view front();            // what goes next (a piece of it)
    void sent(std::size_t n);                          // so much of that went
    void clear();

private:
    std::string now_;       // the frame being sent: it is never cut in two by another
    std::size_t at_ = 0;
    std::vector<std::string> sure_;
    std::size_t next_ = 0;
    std::map<int, std::string> quick_;
    std::size_t bytes_ = 0;
};

} // namespace omsi::online
