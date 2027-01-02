#pragma once
// What two Feditors playing together tell each other, as bytes: reading and writing with every size, range and number
// checked. Nothing here knows of sockets, of Windows nor of the editor: it is tested on its own (src/test/online_test.cpp).
//   Whatever comes from the network is doubtful. Each read_*() gives nothing at all unless the whole message is well formed
//   and within its limits; no path of the other computer is ever taken as it comes (safe_rel).
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace omsi::online {

constexpr std::uint8_t kPlayVersion = 1;
constexpr std::size_t kDatagram = 1200; // the most a message that may be lost takes: it fits the smallest usual network frame
constexpr std::size_t kSureMost = 64 * 1024; // the most one that must arrive takes
constexpr int kPlayers = 8;

enum class Kind : std::uint8_t {
    hello = 1, // version, what it can do
    ping,      // guest -> host: my clock
    pong,      // host -> guest: that, and the room's
    state,     // how a vehicle moves; may be lost
    card,      // which vehicle it is, and its shape
    world,     // host: hour, weather, whether there is traffic
    cars,      // host: cars near that guest; may be lost
    car_names, // host: which files those are
    health,    // everyone: ping and loss, to be shown to the others
};

// ---- bytes ----
struct Writer {
    std::string b;
    void u8(std::uint8_t v) { b.push_back(static_cast<char>(v)); }
    void u16(std::uint16_t v) { u8(static_cast<std::uint8_t>(v)), u8(static_cast<std::uint8_t>(v >> 8)); }
    void u32(std::uint32_t v) { u16(static_cast<std::uint16_t>(v)), u16(static_cast<std::uint16_t>(v >> 16)); }
    void u64(std::uint64_t v) { u32(static_cast<std::uint32_t>(v)), u32(static_cast<std::uint32_t>(v >> 32)); }
    void i16(std::int16_t v) { u16(static_cast<std::uint16_t>(v)); }
    void i32(std::int32_t v) { u32(static_cast<std::uint32_t>(v)); }
    void f32(float v);
    void str(std::string_view s); // at most 65535 bytes
};
struct Reader {
    std::string_view b;
    std::size_t p = 0;
    bool ok = true;
    explicit Reader(std::string_view s) : b(s) {}
    std::uint8_t u8();
    std::uint16_t u16();
    std::uint32_t u32();
    std::uint64_t u64();
    std::int16_t i16() { return static_cast<std::int16_t>(u16()); }
    std::int32_t i32() { return static_cast<std::int32_t>(u32()); }
    float f32(float lo, float hi); // not a number, or out of that: ok = false
    std::string str(std::size_t most);
    void fail() { ok = false; }
    [[nodiscard]] bool done() const { return ok && p == b.size(); } // all of it, and nothing else
};

// ---- names and texts ----
// A file under OMSI as it may be told: "Vehicles\MAN_SD202\SD202.bus". Never absolute, no "..", no drive, no device name, no
// character Windows does not take; only in `folder` and only with one of those endings. "": not one.
[[nodiscard]] std::string safe_rel(std::string_view path, std::string_view folder, std::initializer_list<std::string_view> endings);
// What another wrote, to be shown: UTF-8 put right, no control nor direction-changing characters, no more than `most` letters,
// no more than two line ends in a row when `lines`, none otherwise.
[[nodiscard]] std::string clean_text(std::string_view s, std::size_t most, bool lines = false);
[[nodiscard]] bool safe_id(std::string_view guid); // of a player: 8 to 64 letters and figures (it becomes part of a file's name)

// ---- a vehicle's movement ----
struct State {
    int user = -1;
    std::uint32_t seq = 0;
    std::int64_t at = 0; // ms of the room's clock
    std::int32_t gx = 0, gy = 0;         // the map's tile
    float x = 0.f, y = 0.f, z = 0.f;     // in it, metres
    float heading = 0.f, pitch = 0.f, roll = 0.f; // degrees, heading clockwise from north
    float vx = 0.f, vy = 0.f, vz = 0.f;  // m/s: east, north, up
    float turn = 0.f;                    // degrees a second
    float steer = 0.f;                   // -1..1
    std::uint16_t card = 0;              // which of its cards (Card::number)
    enum Flag : std::uint16_t { driving = 1, brake = 2, left = 4, right = 8, lights = 16, high = 32, doors = 64, walking = 128, airborne = 256, paused = 512 };
    std::uint16_t flags = 0;
};
[[nodiscard]] std::string write(const State& s);
[[nodiscard]] std::optional<State> read_state(std::string_view b);

// ---- which vehicle, and its shape in a few boxes ----
struct Part { // metres in the vehicle's frame: x right, y ahead, z up; turned by `turn` degrees clockwise
    float x = 0.f, y = 0.f, z = 0.f, hx = 0.f, hy = 0.f, hz = 0.f, turn = 0.f;
};
constexpr std::size_t kParts = 48;
struct Card {
    int user = -1;
    std::uint16_t number = 0;
    std::string file;            // safe_rel(.., "Vehicles", {".bus", ".ovh"})
    std::string name;            // as people call it
    std::string paint;           // its livery's name ("": the usual one)
    std::uint64_t print = 0;     // the file's fingerprint (shape.hpp)
    std::vector<Part> parts;     // what it looks like to who does not have it
};
[[nodiscard]] std::string write(const Card& c);
[[nodiscard]] std::optional<Card> read_card(std::string_view b);

// ---- what the host rules ----
struct World {
    std::int16_t year = 2000;
    std::uint8_t month = 1, day = 1;
    float hour = 12.f;          // 0..24
    float speed = 1.f;          // of the clock (0: it stands)
    std::uint8_t weather = 0;   // 0..15, the editor's own numbers
    bool traffic = false;       // there are cars: the host's
    std::uint32_t names = 0;    // which list of car_names goes with them
    std::int64_t at = 0;        // room's ms it was so
};
[[nodiscard]] std::string write(const World& w);
[[nodiscard]] std::optional<World> read_world(std::string_view b);

struct Car {
    std::uint16_t id = 0, model = 0; // model: of the list of names
    std::int8_t dx = 0, dy = 0;      // its tile from that of the message
    float x = 0.f, y = 0.f, z = 0.f, heading = 0.f, speed = 0.f;
    std::uint8_t flags = 0; // 1 brake, 2 left, 4 right, 8 lights
};
constexpr std::size_t kCarsAMessage = 48;
struct Cars {
    std::uint32_t seq = 0, names = 0;
    std::int64_t at = 0;
    std::int32_t gx = 0, gy = 0;
    std::uint8_t part = 0, parts = 1; // of the same moment
    std::vector<Car> cars;
};
[[nodiscard]] std::string write(const Cars& c);
[[nodiscard]] std::optional<Cars> read_cars(std::string_view b);

struct CarNames {
    std::uint32_t names = 0;
    std::vector<std::string> files; // safe_rel(.., "Vehicles" ..); "": none
};
constexpr std::size_t kNames = 400;
[[nodiscard]] std::string write(const CarNames& n);
[[nodiscard]] std::optional<CarNames> read_names(std::string_view b);

struct Ping {
    std::int64_t mine = 0, room = 0; // ms (room: only in the answer)
};
[[nodiscard]] std::string write(const Ping& p, bool answer);
[[nodiscard]] std::optional<Ping> read_ping(std::string_view b, bool answer);

struct Health {
    int user = -1;
    std::uint16_t ping = 0;  // ms, there and back
    std::uint8_t loss = 0;   // %
    bool direct = false;     // its movements go by UDP
};
[[nodiscard]] std::string write(const Health& h);
[[nodiscard]] std::optional<Health> read_health(std::string_view b);

[[nodiscard]] std::optional<Kind> kind_of(std::string_view b);

// ---- what travels by UDP: the same messages with who may send them before ----
// key: a number of 64 bits that the host gave that guest through the room's own connection.
[[nodiscard]] std::string seal(std::uint64_t key, std::string_view message);
[[nodiscard]] bool unseal(std::string_view datagram, std::uint64_t& key, std::string_view& message);

} // namespace omsi::online
