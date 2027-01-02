#pragma once
// What lies in the OMSI folder and no map uses: objects (.sco), splines (.sli) and the textures of both. It starts from every
// map there is, follows what each file names (objects, objects on objects, meshes, their textures and the ones of each
// season) and what is left over is the list. In doubt a file is in use: one that cannot be read keeps its whole folder, and a
// map that cannot be read leaves the list empty. Vehicles, Humans, Fonts and the general Texture folder are never listed.
//
// Nothing is ever deleted here: what the user picks is moved to <OMSI>\.feditor\limpieza\<when>, from where it goes back.
// Only the standard library, so that it is tried without Windows (src/test/omsi_cleaner_test.cpp).

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace omsi::cleaner {

enum class Kind { Object, Spline, Texture };

struct Item {
    std::filesystem::path rel; // from the OMSI folder
    std::string show;          // the same, UTF-8 with "/"
    std::string package;       // "Sceneryobjects/Name": what it is listed under
    Kind kind = Kind::Texture;
    std::uintmax_t bytes = 0;
    bool from_game = false; // it came with OMSI or a DLC of Steam
};

struct Progress {
    enum Stage { Listing, Maps, Following, Done };
    std::atomic<int> stage{Listing};
    std::atomic<float> frac{0.f}; // of the stage
    std::atomic<int> files{0};    // read so far
    std::atomic<bool> stop{false};
};

struct Result {
    std::vector<Item> items; // by package, the biggest package first
    std::uintmax_t bytes = 0;
    int maps = 0;  // folders with tiles that were read
    int tiles = 0;
    std::vector<std::string> unread; // could not be read: what is beside them counts as used
    bool map_unread = false;         // one of them is a map's: nothing can be said, and nothing is listed
    bool cancelled = false;
};

// from_game(rel, lower case with "\"): optional.
[[nodiscard]] Result scan(const std::filesystem::path& omsi_root, Progress& p,
                          const std::function<bool(const std::string&)>& from_game = {});

struct Moved {
    std::vector<std::size_t> done; // places in the list that was given
    std::uintmax_t bytes = 0;
    std::vector<std::string> failed;
    std::filesystem::path batch;
};
[[nodiscard]] Moved set_aside(const std::filesystem::path& omsi_root, const std::vector<Item>& items, Progress& p);

struct Batch {
    std::filesystem::path dir;
    std::string when; // "2027-01-02 15:30"
    std::size_t files = 0;
    std::uintmax_t bytes = 0;
};
[[nodiscard]] std::vector<Batch> batches(const std::filesystem::path& omsi_root); // the newest first
// Back to where each one was. What has another file in its place by now stays aside. How many went back.
std::size_t put_back(const std::filesystem::path& omsi_root, const std::filesystem::path& batch, std::vector<std::string>* failed = nullptr);

// For the tests: what a file names, and a path as it is compared.
[[nodiscard]] std::vector<std::string> names_in(std::string_view bytes);
[[nodiscard]] std::string path_key(std::string_view path); // "" = it leaves the folder

} // namespace omsi::cleaner
