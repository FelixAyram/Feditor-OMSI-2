// The labels ([stringvarnamelist] values) of a tile's objects come back from a save as they were: more than 32 of them,
// empty ones, with "=" in them, not Latin. Without arguments a made-up tile; with <OMSI folder> <tile.map>... real ones,
// written to a temporary copy (the maps are only read).
#include "omsi/editor_map_workspace.hpp"
#include "omsi/game_text.hpp"
#include "omsi/map_types.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using Labels = std::vector<std::vector<std::string>>;

static Labels labels(const omsi::map::MapTileData& t) {
    Labels all;
    for (const auto& o : t.objects) all.push_back(o.strings);
    for (const auto& a : t.attachments) all.push_back(a.object_text_lines);
    for (const auto& s : t.spline_attachments) all.push_back(s.object_text_lines);
    return all;
}

static bool round_trip(const fs::path& from, const fs::path& root, const Labels* want, bool* marked = nullptr) {
    const auto before = omsi::map::load_map_tile(from, root);
    if (!before) return std::cerr << "no load: " << from << '\n', false;
    if (want && labels(*before) != *want) return std::cerr << "read wrong: " << from << '\n', false;
    const char* keep = std::getenv("FEDITOR_KEEP"); // (a folder the saved copies stay in, to compare them from outside)
    const auto dir = keep ? fs::path(keep) / from.parent_path().filename() : fs::temp_directory_path() / "feditor_tile_labels";
    fs::create_directories(dir);
    const auto to = dir / from.filename();
    if (fs::equivalent(dir, from.parent_path())) return std::cerr << "would overwrite its source\n", false;
    if (!omsi::map::write_tile_map_file(to, *before, root, from)) return std::cerr << "no save: " << to << '\n', false;
    const auto after = omsi::map::load_map_tile(to, root);
    if (marked) {
        std::ifstream f(to, std::ios::binary);
        *marked = f.get() == 0xFF && f.get() == 0xFE;
    }
    if (!keep) fs::remove(to);
    if (!after || labels(*after) != labels(*before)) return std::cerr << "labels lost: " << from << '\n', false;
    return true;
}

int main(int argc, char** argv) {
    int bad = 0;
    if (argc > 2) {
        for (int i = 2; i < argc; ++i) bad += round_trip(argv[i], argv[1], nullptr) ? 0 : 1;
        std::cout << (argc - 2 - bad) << " of " << (argc - 2) << " tiles keep their labels\n";
        return bad ? 1 : 0;
    }
    const auto dir = fs::temp_directory_path() / "feditor_tile_labels_src";
    fs::create_directories(dir);
    const auto file = dir / "tile_0_0.map";
    Labels want(3);
    for (int i = 0; i < 40; ++i) want[0].push_back(i % 7 == 3 ? "" : "Label " + std::to_string(i));
    want[1] = {"", "\xE4\xB8\xAD\xE7\x92\xB0", ""};
    want[2] = {"Line=5", "", "A = B"};
    {
        std::ofstream f(file, std::ios::binary);
        f << "[version]\r\n14\r\n\r\n";
        for (int k = 0; k < 2; ++k) {
            f << "Object Nr. " << k << "\r\n[object]\r\n0\r\nSceneryobjects\\Test\\board.sco\r\n" << (k + 1)
              << "\r\n10\r\n20\r\n0\r\n0\r\n0\r\n0\r\n" << want[k].size() << "\r\n";
            for (const auto& s : want[k]) f << s << "\r\n";
            f << "\r\n";
        }
        f << "Object Nr. 2\r\n[attachObj]\r\n0\r\nSceneryobjects\\Test\\plate.sco\r\n3\r\n1\r\n0\r\n0\r\n0\r\n0\r\n0\r\n"
          << want[2].size() << "\r\n";
        for (const auto& s : want[2]) f << s << "\r\n";
        f << "\r\n";
    }
    bool marked = false; // (letters Windows' page has not: only UTF-16 keeps them)
    bad = round_trip(file, dir, &want, &marked) ? 0 : 1;
    if (!marked && !omsi::text::fits(want[1][1], omsi::text::game_page())) ++bad, std::cerr << "not in UTF-16\n";
    { // and a plain one is written as it always was
        std::ofstream f(file, std::ios::binary | std::ios::trunc);
        f << "[version]\r\n14\r\n\r\nObject Nr. 0\r\n[object]\r\n0\r\nSceneryobjects\\Test\\board.sco\r\n1\r\n10\r\n20\r\n0\r\n0\r\n0\r\n0\r\n1\r\nPlain\r\n\r\n";
    }
    if (!round_trip(file, dir, nullptr, &marked)) ++bad;
    if (marked) ++bad, std::cerr << "a plain tile went to UTF-16\n";
    fs::remove_all(dir);
    std::cout << (bad ? "FAIL\n" : "ok\n");
    return bad;
}
