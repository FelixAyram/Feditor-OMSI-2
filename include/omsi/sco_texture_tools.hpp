#pragma once

// The textures of .sco objects, always on copies in a folder of their own (the author's files are only read):
//  - save_edited: an object with some of its pictures changed (tone, details, stickers and words, another picture, its
//    place on the faces);
//  - bake: one or several objects brought to one single texture, their UVs rewritten to it. What cannot go in without
//    looking different (moving or script-made textures, texts, masks, faces that repeat a texture too often...) stays with
//    its own texture and is told, with the reason.
// The copy takes along whatever the .sco names (meshes, scripts, sounds, night and season pictures).
// Nothing here draws in the editor's scene or needs the graphics card: look() is a small picture made by the processor.

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "omsi/o3d_format.hpp"

namespace omsi::sco_texture {

struct Picture {
    int w = 0, h = 0;
    std::vector<std::uint8_t> rgba;
    [[nodiscard]] bool ok() const { return w > 0 && h > 0; }
};
using PicturePtr = std::shared_ptr<const Picture>;

// Pictures read off the disk, the last ones kept (up to `most` bytes; longest: only a small version of each). From any
// thread.
class Pictures {
public:
    explicit Pictures(std::size_t most = 256u << 20, int longest = 0) : most_(most), longest_(longest) {}
    [[nodiscard]] PicturePtr get(const std::filesystem::path& file); // null: it cannot be read

private:
    struct One {
        std::filesystem::path file;
        PicturePtr pic;
    };
    std::mutex mu_;
    std::vector<One> kept_; // the last used at the end
    std::size_t most_ = 0, bytes_ = 0;
    int longest_ = 0;
};

// Why a material keeps its own texture in a bake.
enum class Why : std::uint8_t {
    none,
    x_model,    // a .x mesh
    locked,     // an encrypted .o3d: its author does not want it changed
    skinned,    // a mesh with bones
    no_texture, // only a colour
    missing,    // the texture is not there or cannot be read
    script,     // [matl_change], [matl_freetex], [useScriptTexture]: another picture takes its place
    text,       // [useTextTexture]
    moves,      // [texcoordtransX/Y]
    mask,       // [matl_transmap], [matl_bumpmap], [matl_envmap_mask], [matl_lightmap]: a second picture on the same UVs
    paint,      // a [CTCTexture]
    ground,     // the texture has its own .cfg (terrain, puddles, kind of road)
    repeats,    // its faces repeat it too many times
    bad_uv,     // UVs that are no numbers
    unsure,     // two [matl] for it, or one that does not say which
    chosen,     // the user left it out
    clash,      // another texture has the same name and the mesh cannot be written
};
[[nodiscard]] const char* why_text(Why w); // in Spanish, for tr_lit

// A [matl] / [matl_change] of the .sco with what follows it.
struct Block {
    struct Mod {
        std::string tag; // lower case, with its brackets
        std::vector<std::string> values;
    };
    int from = 0, to = 0; // its lines (to: one past the last)
    int mesh = -1;
    std::string texture;
    int nth = -1, nth_line = -1; // which of the mesh's materials with that texture
    bool change = false;
    std::vector<Mod> mods;
    [[nodiscard]] const Mod* mod(const char* tag) const;
};

struct Slot { // a material of a mesh
    std::string name;              // its texture, as the model says it
    std::filesystem::path texture; // the file (empty: not found)
    int block = -1;                // its [matl] in Object::blocks
    Why why = Why::none;
};

struct Mesh {
    int value_line = -1; // the line of the .sco that names it
    std::filesystem::path file;
    std::vector<o3d::Vertex> v; // as in the file
    std::vector<o3d::TriangleU32> t;
    std::vector<o3d::Material> mats;
    bool has_axes = false;
    o3d::TransformBlock axes{};
    Why why = Why::none; // it cannot be written (it is copied as it is)
    bool x_file = false;
    float lod = 1.f;
    int lod_index = 0;
    std::vector<Slot> slots; // one a material
};

struct Object {
    std::filesystem::path sco;
    std::vector<std::string> lines; // bytes of the PC's page, as OMSI reads them
    std::vector<Mesh> meshes;
    std::vector<Block> blocks;
    std::vector<std::string> paints; // the textures [CTCTexture] changes, lower case
    bool all_textures = false;       // it picks textures by name while it runs: the copy needs its whole folder
    std::string why;                 // it cannot be copied (Spanish, for tr_lit)
    [[nodiscard]] std::vector<std::filesystem::path> textures() const; // each once
    [[nodiscard]] bool writes_all(const std::filesystem::path& texture) const; // every mesh with it can be written
};
[[nodiscard]] Object read_object(const std::filesystem::path& sco, const std::filesystem::path& omsi_root);

// ---- one picture changed ----

struct Layer { // a sticker or some words
    std::filesystem::path file;
    std::string text; // UTF-8 (instead of a file)
    float colour[3]{1.f, 1.f, 1.f};
    bool bold = true;
    float x = 0.5f, y = 0.5f; // its middle, 0..1 of the texture
    float size = 0.3f;        // its width, 0..1 of the texture's
    float turn = 0.f;         // degrees
    float opacity = 1.f;
    int mode = 0; // 0 over it, 1 darkens it, 2 lights it up
};

struct Place { // where the texture lies on the faces
    float u = 0.f, v = 0.f; // moved, in textures
    float size = 1.f;       // how big it looks
    float turn = 0.f;       // degrees
    bool flip_u = false, flip_v = false;
    [[nodiscard]] bool moved() const { return u != 0.f || v != 0.f; }
    [[nodiscard]] bool shaped() const { return size != 1.f || turn != 0.f || flip_u || flip_v; }
    void apply(float& uu, float& vv) const;
};

struct Edit {
    std::filesystem::path replace; // another picture in its place
    bool keep_alpha = true;        // with the holes and the glass of the one there was
    bool drop_night = false;       // without the lit windows of the one there was
    // tone
    float hue = 0.f;        // degrees
    float saturation = 1.f; // 0..2
    float light = 0.f;      // -1..1
    float contrast = 1.f;   // 0..2
    float tint[3]{0.8f, 0.3f, 0.2f};
    float tint_amount = 0.f;
    bool only = false; // the tone only where it looks like this colour
    float only_colour[3]{0.5f, 0.5f, 0.5f};
    float only_range = 0.15f;
    // details
    float sharpen = 0.f, grain = 0.f, dirt = 0.f; // 0..1
    int enlarge = 1;                              // 1, 2, 4 times as many pixels
    std::vector<Layer> layers;
    Place place;

    [[nodiscard]] bool tone() const { return hue != 0.f || saturation != 1.f || light != 0.f || contrast != 1.f || tint_amount > 0.f; }
    [[nodiscard]] bool paints() const { return !replace.empty() || tone() || sharpen > 0.f || grain > 0.f || dirt > 0.f || enlarge > 1 || !layers.empty(); }
    [[nodiscard]] bool any() const { return paints() || drop_night || place.moved() || place.shaped(); }
};
// longest: its longer side at most, for a quick look (0: as it is).
[[nodiscard]] Picture apply(const Picture& was, const Edit& e, Pictures& files, int longest = 0);

struct Saved {
    std::filesystem::path sco;
    std::string error; // (Spanish, for tr_lit)
    int files = 0;
    std::uint64_t bytes = 0;
};
// The object with those pictures changed, as <folder>\<name>\<name>.sco (another number if there is one already).
[[nodiscard]] Saved save_edited(const Object& o, const std::vector<std::pair<std::filesystem::path, Edit>>& edits,
                                const std::filesystem::path& folder, const std::string& name, const std::filesystem::path& omsi_root,
                                Pictures& files);

// ---- several objects, one texture ----

struct Progress {
    std::atomic<float> done{0.f};
    std::atomic<bool> stop{false};
};
struct BakeIn {
    std::vector<std::filesystem::path> objects;
    std::filesystem::path omsi_root, folder; // where <name>\ goes
    std::string name;
    int largest = 4096;                             // side of the texture at most
    bool cut = true;                                // faces that repeat a texture are cut where it starts again
    bool write = true;                              // false: only what would come out
    std::vector<std::filesystem::path> keep_out;    // textures the user wants as they are
};
struct BakeOut {
    struct Left {
        std::string object, texture;
        Why why = Why::none;
    };
    std::string error;
    std::vector<std::pair<std::filesystem::path, std::filesystem::path>> made; // the object, its copy
    std::vector<Left> left;                                                     // materials with their own texture still
    std::vector<std::pair<std::string, std::string>> refused;                   // objects out altogether, and why
    std::vector<std::filesystem::path> inside;                                  // the textures that went in
    int w = 0, h = 0;
    float scale = 1.f; // of the pictures inside it (1: every pixel)
    float full = 0.f;  // of the texture's room, 0..1
    int textures = 0;  // in it
    int materials_before = 0, materials_after = 0; // each one is a draw
    std::size_t triangles_before = 0, triangles_after = 0;
    int seasons = 0;
    bool alpha = false, night = false;
    std::filesystem::path texture;
};
[[nodiscard]] BakeOut bake(const BakeIn& in, Pictures& files, Progress* p = nullptr);

// ---- a look at it ----

struct Dress { // a texture shown another way
    std::filesystem::path texture;
    PicturePtr picture; // null: its own
    Place place;
};
struct Scene {
    struct Tri {
        float p[3][3], uv[3][2], light[3];
        int pic = -1;
        std::uint8_t alpha = 0;
        bool both = false; // drawn from both sides
        float colour[3]{0.7f, 0.7f, 0.7f};
    };
    std::vector<Tri> tris;
    std::vector<std::vector<Picture>> pics; // each with its smaller versions
    float mid[3]{}, radius = 1.f;
};
[[nodiscard]] Scene scene_of(const Object& o, Pictures& files, const std::vector<Dress>& dress = {}, bool every_lod = false);
// zoom 1: all of it. fine: so many samples a side for each pixel. sharp: always the textures' own pixels.
[[nodiscard]] Picture look(const Scene& s, float yaw_deg, float pitch_deg, float zoom, int w, int h, int fine = 2, bool sharp = false);

// ---- files ----

bool write_dds(const std::filesystem::path& file, const Picture& p, bool alpha); // DXT1 / DXT5 with its smaller versions
bool write_tga(const std::filesystem::path& file, const Picture& p);
[[nodiscard]] std::string plain_name(const std::string& utf8); // only plain letters: OMSI reads names in the PC's page

} // namespace omsi::sco_texture
