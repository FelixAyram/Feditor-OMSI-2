#pragma once
// Search of .sco / .sli files and the folders that hold them ("+ Agregar", scan folder, aerosol, replace).
// Everything that touches the disk or walks the list runs on two worker threads; the panel only reads the last
// answer. The index of a root is kept on disk, so from the second start on it answers at once (also on an HDD)
// and is brought up to date behind.

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace omsi::ui::asset_search {

struct Hit {
    bool dir = false;
    std::filesystem::path path;
    std::string name;  // UTF-8
    std::string where; // folder it is in, from the root
    std::uint64_t size = 0;
    std::int64_t mtime = 0;
    std::uint32_t files = 0; // folders: files of this kind in it and below
};

struct Query {
    std::filesystem::path root; // what is indexed (Sceneryobjects, Splines, or a folder elsewhere)
    std::filesystem::path cwd;  // listed when the text is empty
    std::string text;
    bool spline = false;
    int sort = 0; // 0 name (best match first when searching), 1 date, 2 size
    bool desc = false;
};

struct Results {
    std::vector<Hit> hits;
    std::size_t total = 0;  // before the cut
    bool searching = false; // an answer to a text (not a folder listing)
};

struct Status {
    bool usable = false;   // there is an index to search in
    bool scanning = false; // reading folders now
    std::uint32_t dirs = 0;
    std::uint32_t files = 0;
    float fraction = -1.f; // < 0: total not known yet
};

// Never blocks. `pending` = a newer answer is on its way (the returned one is the previous).
std::shared_ptr<const Results> query(const Query& q, bool& pending);
Status status(const std::filesystem::path& root);
void refresh(const std::filesystem::path& root); // read the folders again
void hold(bool on);                              // a map is being read: the folders wait, on a spinning disk both took minutes

// Every file of the kind under `dir`, from the index. False when the index does not cover it yet.
bool files_under(const std::filesystem::path& dir, bool spline, std::size_t max, std::vector<std::filesystem::path>& out);

// The folders things are taken from most (kept between sessions).
void note_use(const std::filesystem::path& file, bool spline);
std::vector<std::filesystem::path> top_folders(bool spline, std::size_t n);

} // namespace omsi::ui::asset_search
