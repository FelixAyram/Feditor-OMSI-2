#pragma once

// The Workshop: lines people share (each one's Feditor makes the map again from its recipe, map_share.hpp) and buses to
// download. The list, the profiles and the stars are kept by a small server (tools/workshop_server); nothing is asked of it
// until the window is opened. Every call here waits for the net: on a worker.

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace omsi::routegen {
struct SharedMap;
}

namespace omsi::workshop {

// Where it is ("" it is not open yet). FEDITOR_TEST_WORKSHOP says another one, to try it.
inline constexpr const char* kServer = "https://feditor-workshop.feditor.workers.dev";
[[nodiscard]] std::string server();

struct Item {
    int id = 0, user = 0;
    bool bus = false;
    std::string title, about, line, place, cc, version, author;
    std::string url, sha256; // a bus's file
    double km = 0, rating = 0;
    int tiles = 0, stops = 0, downloads = 0, votes = 0;
    int mine = 0;     // the half stars this user gave, 0 none yet
    bool got = false; // this user has downloaded it
    std::uint64_t bytes = 0;
};
struct Page {
    std::vector<Item> items;
    bool more = false;
    std::string error; // (translated) "" it went well
};
struct Query {
    bool buses = false;
    int sort = 0; // 0 the most downloaded, 1 the best rated, 2 the newest
    std::string text;
    int user = 0; // of this one only
    int page = 0;
};
struct Profile {
    int id = 0, items = 0, downloads = 0, votes = 0;
    double rating = 0;
    std::string name, error;
};

[[nodiscard]] Page list(const Query& q);
[[nodiscard]] Profile profile(int user); // 0: this PC's own (id 0 when it has none yet)
// These ones make this PC a profile the first time: a key kept beside the editor's settings, without mail or password.
// "" done, else why not (translated).
[[nodiscard]] std::string set_name(const std::string& name);
[[nodiscard]] std::string publish(const routegen::SharedMap& m, const std::string& title, const std::string& about);
[[nodiscard]] std::string recipe(const Item& i, std::string& err);
std::string mark_got(int item);
[[nodiscard]] std::string rate(int item, int half); // 1..10 half stars
[[nodiscard]] std::string report(int item, const std::string& why);
[[nodiscard]] std::string remove(int item);

// A bus into the game: its folder under Vehicles and the fonts it brings. A font that is there already stays.
[[nodiscard]] std::string install_bus(const Item& i, const std::filesystem::path& omsi_root, std::atomic<float>& progress, const std::atomic<bool>& stop);

// (of these, what the tests look at)
[[nodiscard]] Page read_page(const std::string& json);
[[nodiscard]] std::string quoted(const std::string& utf8); // as JSON writes it
[[nodiscard]] bool bus_path(const std::string& name);      // may a file of a bus's .zip go there

} // namespace omsi::workshop
