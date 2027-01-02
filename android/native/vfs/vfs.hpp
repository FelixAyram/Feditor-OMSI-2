#pragma once
// The files of the phone as one folder that the rest of the program reads with its ordinary calls.
//
// Android gives an app the folder the user picks as a list of documents, not as paths: fopen() cannot open them. So the
// chosen folder is listed once into memory ("raw" tree) and the calls of the C library (open, stat, opendir...) are
// diverted at link time (wrap.cpp, --wrap): a path below /feditor is answered from the tree and opened by the system's
// document provider; any other path goes to the real call. The map readers of the PC and the vehicle library work on it
// unchanged, and a name is found whatever its capitals, as on Windows.
//
//   /feditor/raw/...   the chosen folder as it is, with the .zip files opened as folders ("name.zip!")
//   /feditor/omsi/...  one OMSI made of it: the game first, then every add-on folder or .zip that looks like one
#include <cstdint>
#include <ctime>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace feditor::vfs {

inline constexpr std::string_view k_mount = "/feditor";
inline constexpr std::string_view k_raw = "/feditor/raw";
inline constexpr std::string_view k_omsi = "/feditor/omsi";

using NodeId = std::uint32_t;
inline constexpr NodeId k_none = 0xFFFFFFFFu;

// Where the files really are. Ids are the provider's own text (a document id, a path).
struct Provider {
    virtual ~Provider() = default;
    virtual int open(const std::string& id, const char* mode /* "r", "w" (empties it), "rw" */) = 0; // a descriptor, or -1
    virtual std::string create(const std::string& parent_id, const std::string& name, bool dir) = 0;  // its id; "": it could not
    virtual bool remove(const std::string& id) = 0;
    virtual std::string rename(const std::string& id, const std::string& name) = 0;
    // id of a child from its parent's ("" : ask nobody, it is kept with the node)
    virtual std::string child_id(const std::string& parent_id, const std::string& name) = 0;
};
// The same folder by path: with Android's "all files" access, for the app's own storage, and on a PC in the tests.
std::shared_ptr<Provider> posix_provider();

struct Listed { // one entry while listing
    std::string name;
    std::string id; // "": child_id() of its parent gives it
    bool dir = false;
    std::uint64_t size = 0;
    std::int64_t mtime = 0; // seconds
};

// ---- building the raw tree ----
struct Builder; // not yet visible to anybody: the old tree stays in use until publish()
std::shared_ptr<Builder> begin(std::shared_ptr<Provider> provider, std::string root_id);
NodeId root(Builder& b);
// Adds the entries of one folder; ids of the sub-folders added, in order (thread-safe).
std::vector<std::pair<NodeId, std::string>> add(Builder& b, NodeId dir, const std::vector<Listed>& entries);
std::size_t count(Builder& b);
void scan_posix(Builder& b); // the whole folder of posix_provider
bool save_index(Builder& b, const std::string& file);
bool load_index(Builder& b, const std::string& file);

struct Root { // something that looks like an OMSI (whole or a part of it)
    std::string path; // below /feditor/raw
    bool game = false; // the game itself (or the most complete one)
};
struct Found {
    std::vector<Root> roots;
    std::vector<std::string> zips_opened;
    std::vector<std::string> zips_bad;      // damaged, or with a password
    std::vector<std::string> other_archives; // .rar, .7z: to be unpacked by the user
    std::vector<std::string> proton_maps;   // raw paths of Proton Bus map mods (.map.txt)
    std::vector<std::string> proton_buses;  // (.bus.txt)
    std::size_t files = 0, folders = 0;
};
// Opens the .zip files, finds the roots, lays them over each other and makes it all visible.
Found publish(std::shared_ptr<Builder> b);
void unmount();

// Temporary files (a file inside a .zip is unpacked there when opened, and gone when closed).
void set_cache_dir(const std::string& dir);

// ---- asking the visible tree ----
struct Entry {
    std::string name;
    bool dir = false;
    std::uint64_t size = 0;
    std::int64_t mtime = 0;
};
bool is_ours(std::string_view path);
bool stat(std::string_view path, Entry& out);
bool list(std::string_view path, std::vector<Entry>& out);
bool read_only(std::string_view path); // inside a .zip: saving makes a copy of it in the game's folder
std::string real_location(std::string_view path); // for the user: where in the chosen folder it is

// ---- the calls behind wrap.cpp (errno set; -1 on error) ----
int open(std::string_view path, int flags);
int mkdir(std::string_view path);
int remove(std::string_view path, bool dir);
int rename(std::string_view from, std::string_view to);
std::uint64_t opens(); // files opened so far, and how long it took: shown in the report of the phone's own speed
double open_ms();

std::string fold(std::string_view utf8); // lower case, as file names are compared

} // namespace feditor::vfs
