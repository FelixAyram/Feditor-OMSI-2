#pragma once
// Lists of objects of the user's own, for the generator to use in place of the game's usual ones: which lamps, trees, houses,
// shelters... Kept as text, one file each, in <OMSI>\.feditor\objetos, so a list can be handed to somebody else.
#include <array>
#include <filesystem>
#include <iosfwd>
#include <string>
#include <vector>

namespace omsi::routegen {

enum class ObjectKind { lamp, tree, house, shelter, stop_sign, bench, bin, count };
constexpr int kObjectKinds = static_cast<int>(ObjectKind::count);

struct ListedObject {
    std::string path; // from the game's folder: "Sceneryobjects\\...\\x.sco" (UTF-8)
    int face = -1;    // which way its front looks: 0 its own +x, 1 +y, 2 -x, 3 -y; -1 as the usual ones of its kind
};

struct ObjectList {
    std::string name; // "" = the usual objects
    std::array<std::vector<ListedObject>, kObjectKinds> of;
    bool only_these_houses = false; // also where the map has the real houses drawn
    [[nodiscard]] const std::vector<ListedObject>& operator[](ObjectKind k) const { return of[static_cast<std::size_t>(k)]; }
    [[nodiscard]] std::vector<ListedObject>& operator[](ObjectKind k) { return of[static_cast<std::size_t>(k)]; }
    [[nodiscard]] bool empty() const;
};

[[nodiscard]] int usual_face(ObjectKind k);
// What an object is by what its file and its folder are called, an ObjectKind (-1: none of them). tree: its .sco is a [tree].
[[nodiscard]] int object_kind(const std::string& path, bool tree);

[[nodiscard]] std::vector<std::string> object_lists(const std::filesystem::path& omsi_root);
[[nodiscard]] ObjectList load_object_list(const std::filesystem::path& omsi_root, const std::string& name);
bool save_object_list(const std::filesystem::path& omsi_root, const ObjectList& l);
// How a list names an installed object: from OMSI's folder on, however that folder was written ("" not one of its objects).
[[nodiscard]] std::string object_path(const std::filesystem::path& omsi_root, const std::filesystem::path& sco);
bool delete_object_list(const std::filesystem::path& omsi_root, const std::string& name);

// Its lines ("ob ..."), in a file of its own or among others.
void write_object_list(std::ostream& f, const ObjectList& l);
bool read_object_line(const std::string& line, ObjectList& l); // false: not one of them

// What an installed map uses, sorted into kinds by what its objects are called; the way they face from the streets beside them.
// Reads at most `most_tiles` of its tiles. Slow: for a worker.
[[nodiscard]] ObjectList objects_of_map(const std::filesystem::path& omsi_root, const std::string& map, int most_tiles = 60);

} // namespace omsi::routegen
