#pragma once
// The game's files: .scs archives (HashFS 1 and 2, or a plain .zip under that name) and mod folders, one over the other as
// the game stacks them: what is added last wins.

#include "ets2/common.hpp"

#include <filesystem>
#include <memory>
#include <optional>

namespace omsi::ets2 {

[[nodiscard]] u64 city_hash64(const char* s, std::size_t n);
[[nodiscard]] u64 path_hash(std::string_view path, u16 salt); // without the leading '/'

struct DirEntry {
    std::string name;
    bool dir = false;
};

// What a HashFS 2 archive keeps of a .tobj: its picture's size and format with the pixels, as they are for a .dds
struct PackedTexture {
    u32 width = 0, height = 0, mips = 1, dxgi = 0;
    std::string pixels; // empty: packed in a way (GDeflate) this does not unpack
};

class Archive {
public:
    virtual ~Archive() = default;
    virtual std::optional<std::string> read(const std::string& path) = 0; // '/' between, none in front, lower case
    virtual std::optional<std::vector<DirEntry>> list(const std::string& path) = 0;
    virtual std::optional<PackedTexture> texture(const std::string&) { return std::nullopt; }
    virtual bool has(const std::string& path) = 0;
    // Of an archive whose list of files was taken out: looks for the maps of those names and for what def/world needs.
    virtual void find_hidden(const std::vector<std::string>& /*maps*/) {}
    bool unlock = false; // see Files::unlock
    int locked = 0; // files that could not be read because they are encrypted
};

class Files {
public:
    // Also open what is only marked as locked: a .zip that says it has a password and has none, a HashFS archive without its
    // list of files, scrambled .sii ("3nK"). What is really encrypted stays closed. Set it before add; never for the game's.
    bool unlock = false;
    // false with why (Spanish, untranslated) when it cannot be opened. game: SCS's own, which is never copied from.
    bool add(const std::filesystem::path& p, bool game, std::string& why);
    [[nodiscard]] std::optional<std::string> read(const std::string& path, bool* game = nullptr);
    [[nodiscard]] std::optional<PackedTexture> texture(const std::string& path, bool* game = nullptr);
    [[nodiscard]] std::vector<DirEntry> list(const std::string& path); // of all of them together
    [[nodiscard]] bool has(const std::string& path, bool* game = nullptr);
    [[nodiscard]] int locked() const;
    [[nodiscard]] bool empty() const { return mounts_.empty(); }

private:
    bool open(const std::filesystem::path& p, bool game, std::string& why);
    struct Mount {
        std::unique_ptr<Archive> a;
        bool game = false;
    };
    std::vector<Mount> mounts_;
};

[[nodiscard]] std::string clean_path(std::string_view p); // lower case, '/' only, none in front or at the end
[[nodiscard]] bool read_disk(const std::filesystem::path& p, std::string& out);
[[nodiscard]] bool write_disk(const std::filesystem::path& p, const std::string& s);

} // namespace omsi::ets2
