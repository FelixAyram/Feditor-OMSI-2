#pragma once
// A map as it is drawn: read by tiles on the worker threads, ready for the graphics card. Nothing here draws.
#include "engine/mat.hpp"
#include "engine/textures.hpp"

#include "omsi/map_tile_layout.hpp"
#include "omsi/map_types.hpp"
#include "omsi/sco_types.hpp"
#include "omsi/spline_types.hpp"

#include <functional>
#include <list>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <vector>

namespace omsi::editor {
struct TerrainHoleRing;
}
namespace feditor {
namespace fs = std::filesystem;
namespace om = omsi::map;

struct Vtx { // 24 bytes
    float p[3];
    float uv[2];
    std::int8_t n[4];
};
static_assert(sizeof(Vtx) == 24);
inline std::int8_t n8(float v) { return static_cast<std::int8_t>(std::lround(std::fmax(-1.f, std::fmin(1.f, v)) * 127.f)); }

enum class Layer : std::uint8_t { ground, road, normal }; // ground: under the terrain's height; road: lies on it
struct Part {
    std::uint32_t first = 0, count = 0;
    Texture* tex = nullptr;
    std::uint8_t alpha = 0; // 0 opaque, 1 cut out, 2 see-through
    bool no_depth = false;  // [matl_noZwrite]: what is behind it shows whatever comes first
    bool two_sided = false;
    std::uint8_t lod = 0;   // index into Model::lods
    std::int16_t mesh = -1; // (a vehicle: its mesh, moved and hidden on its own)
    float color[3] = {1, 1, 1};
    bool glow = false;
    std::int16_t text = -1; // texttexture index: the picture is the instance's own
    bool own = true;        // without that picture it is not drawn (else it keeps the model's)
    // what scripts move, as indices into Model::vars, -1 none: the lamp's variable, the picture's place, how much it shows
    std::int16_t change = -1 /* -2: at night */, slide_x = -1, slide_y = -1, fade = -1;
    Texture* on = nullptr;  // while `change` is on: in place of its picture, or (add) its glow over it
    bool add = false;
    Texture* map = nullptr; // [matl_lightmap]: how the light of the saloon or the desk falls on it, as strong as `map_var` says
    std::int16_t map_var = -1;
    bool hidden = false;    // not seen until a script says so
    float rough = 0.85f, mirror = 0.04f; // how it shines, where the quality shows it
};
struct Mesh { // vertices and triangles on their way to the card
    std::vector<Vtx> v;
    std::vector<std::uint32_t> i;
};
struct Model {
    std::string key;
    Mesh mesh; // (emptied once it is on the card)
    std::vector<Part> parts;
    std::vector<float> lods{0.f}; // screen size from which each level is shown, finest first
    V3 centre;
    float radius = 1.f;
    float box_lo[3] = {0, 0, 0}, box_hi[3] = {0, 0, 0};
    Layer layer = Layer::normal;
    std::vector<std::string> vars; // the variables of scripts its parts follow
    std::vector<std::pair<std::string, std::string>> named; // [matl_freetex]: the picture a string names (its label, the picture of the file)
    bool live = false;   // an object whose picture its script, or the map's texts, change
    bool helper = false; // a mark of the editor (entry points, parking places): not drawn while driving
    std::size_t bytes = 0;
    std::vector<float> walk; // a street's or crossing's faces to drive on, 9 floats each
    // the card's side (drawing thread only)
    std::uint32_t vao = 0, vbo = 0, ibo = 0;
    bool wide = false; // 32-bit indices
    std::uint64_t used = 0;
};

enum class Kind : std::uint8_t { none, object, attached, on_spline, spline, terrain };
struct Instance {
    std::shared_ptr<Model> model;
    Mat at;           // in its tile
    std::int32_t id = 0;
    Kind kind = Kind::object;
    float scale = 1.f; // (trees)
};
struct Strip { // the splines of a tile with one picture
    Texture* tex = nullptr;
    std::uint8_t alpha = 0;
    std::uint32_t first = 0, count = 0;
};
struct SplineSpan { // which triangles are whose, for picking and for hiding the one being moved
    std::int32_t id = 0;
    std::uint32_t first = 0, count = 0;
};
struct GroundLayer {
    Texture* tex = nullptr;
    float repeat = 60.f; // metres
    std::vector<std::uint8_t> mask; // empty: the whole tile
    int mask_w = 0, mask_h = 0;
};
// A lamp of an object of the map. glow: what is seen of it, metres across; reach: how far it lights the street
struct Lamp {
    V3 at, dir, rgb{1, 1, 1}; // (the map's metres; no direction: every way)
    float glow = 0, reach = 0;
    std::int32_t object = 0;
    std::string variable;
};
struct TileBuild {
    std::vector<Lamp> lamps;
    int gx = 0, gy = 0;
    float ox = 0, oy = 0, size = 300; // its corner in the map's metres
    std::shared_ptr<const om::MapTileData> data;
    std::vector<float> heights; // as drawn: pulled to the roads
    Mesh ground;
    std::vector<GroundLayer> layers;
    Mesh roads;
    std::vector<Strip> strips;
    std::vector<SplineSpan> spans;
    std::vector<Instance> instances;
    std::vector<om::MapObjectInst> scripted;       // those with a script, lights or texts, in the map's metres
    std::vector<std::shared_ptr<Model>> scripted_models;
    float z_lo = 0, z_hi = 0;
    std::uint32_t version = 0;
    int missing = 0; // objects whose file is not there
};

struct TileKey {
    int x = 0, y = 0;
    auto operator<=>(const TileKey&) const = default;
};

class Scene {
public:
    Scene(Textures& tex, fs::path omsi) : tex_(tex), omsi_(std::move(omsi)) {}
    bool open(const fs::path& global_cfg, std::string& error);
    const om::GlobalMap& global() const { return global_; }
    const fs::path& omsi() const { return omsi_; }
    std::vector<TileKey> tiles() const;
    bool has(TileKey k) const;
    void corner(TileKey k, float& x, float& y, float& size) const;
    V3 entry(std::size_t i) const; // where an entry point of global.cfg is
    TileKey tile_at(float x, float y) const; // (one of the map, or the cell where there is none)

    // the contents of a tile's file, on the map's grid; what was edited stays
    std::shared_ptr<const om::MapTileData> data(TileKey k);
    std::shared_ptr<const om::MapTileData> peek(TileKey k); // the same, without keeping it
    std::shared_ptr<const std::vector<float>> heights(TileKey k); // its .terrain
    void set_data(TileKey k, std::shared_ptr<const om::MapTileData> d);
    void set_heights(TileKey k, std::shared_ptr<const std::vector<float>> h);
    void forget_far(const std::vector<TileKey>& keep); // (edited ones are kept)

    std::shared_ptr<TileBuild> build(TileKey k);
    std::shared_ptr<Model> model(const fs::path& sco);
    std::shared_ptr<Model> tree(const fs::path& sco, const std::string& picture);
    // the faces of one spline, in metres from the corner (x, y)
    bool spline_faces(const om::SplineInst& sp, float x, float y, TileBuild& out);
    float ground_z(float x, float y); // of the tiles read so far

    std::uint32_t version(TileKey k);
    void touch(TileKey k); // its picture is out of date
    // Models nobody holds any more; free_gl runs for each (drawing thread). all: also those of things out of sight.
    void drop_models(const std::function<void(Model&)>& free_gl);
    void each_model(const std::function<void(Model&)>& f);
    void forget_models(); // the card lost them: read again when drawn
    void drop_kept(); // everything read, but what was edited
    std::size_t model_count();
    // The .terrain is read by other threads too: a tile's drawn heights, once built
    void keep_drawn(TileKey k, std::shared_ptr<const std::vector<float>> h);

private:
    struct Kept {
        std::shared_ptr<const om::MapTileData> data;
        std::shared_ptr<const std::vector<float>> heights, drawn;
        bool edited = false;
        std::uint32_t version = 1;
    };
    std::shared_ptr<Model> make_model(const fs::path& sco, const std::string& key);
    fs::path file_of(TileKey k) const;
    Textures& tex_;
    fs::path omsi_;
    om::GlobalMap global_;
    om::MapTileLayout layout_;
    std::map<TileKey, std::size_t> index_;
    std::mutex mu_, parse_mu_;
    std::map<TileKey, Kept> kept_;
    std::mutex model_mu_;
    std::unordered_map<std::string, std::shared_ptr<Model>> models_;
};

// The pieces of make_model that a vehicle shares
struct ModelMaker {
    Textures& tex;
    Model& m;
    std::unordered_map<std::string, Texture*> found;
    bool vehicle = false; // its meshes are placed by the simulation, and one without a material is only a place
    std::map<std::string, fs::path> paint = {}; // picture (lower case) -> the one of its colour scheme
    int text_base = 0, script_base = -1; // where its texts and the pictures its script draws begin among the instance's own
    const std::vector<std::pair<std::string, std::string>>* ctc = nullptr; // [CTCTexture]s: the script chooses their picture
    Texture* picture(const fs::path& mesh, const fs::path& owner, const std::string& name, bool alpha, const std::string& mask = {});
    bool add(const fs::path& mesh_file, const fs::path& owner, const std::vector<omsi::model_cfg::ModelCfgMaterial>& mats, int lod, int mesh_no, const V3& offset,
             const std::vector<omsi::o3d::Vertex>* other_vertices = nullptr, const std::vector<std::string>* defaults = nullptr);
    std::int16_t var(const std::string& name);
    void finish(); // bounds, and the parts with the same look put together
};
std::vector<float> flat_heights(float z);
// ground_cut.cpp: g is the whole ground (dim x dim points, in rows); what lies inside the outlines is taken out
void cut_ground(Mesh& g, int dim, float size, const std::vector<omsi::editor::TerrainHoleRing>& outlines);
} // namespace feditor
