#pragma once
// Draws the map with OpenGL ES 3.0, or 2.0 where there is no other. Everything is placed relative to the eye, so that a big map does not shake.
#include "engine/gl.hpp"
#include "engine/scene.hpp"

#include <unordered_set>

namespace feditor {
struct Profile { // how much the phone is asked for
    const char* name;
    float view;           // metres
    int texture_edge;
    std::size_t texture_bytes;
    float small;          // things under this share of the screen's height are left out
    float lod;            // > 1: the finer shapes from further away
    float pixels;         // share of the screen's own pixels drawn
    int shadows = 0;      // of the sun: 0 none, 1 near ones, 2, 3 far and sharp
    bool rich = false;    // PBR
    bool relief = false;  // (of them) depth of the streets and walls
    bool mirror = false;  // and what is round it in the panes and paint
    int smooth = 0;       // samples a dot, for the edges
};
inline constexpr Profile k_profiles[5] = {{"low", 350.f, 128, 70u << 20, 0.022f, 0.6f, 0.65f},
                                          {"medium", 650.f, 256, 140u << 20, 0.014f, 1.f, 0.8f},
                                          {"high", 1200.f, 512, 280u << 20, 0.008f, 1.5f, 1.f, 1, true},
                                          {"ultra", 1500.f, 1024, 600u << 20, 0.006f, 2.f, 1.f, 3, true, true, true, 4},
                                          {"least", 190.f, 128, 32u << 20, 0.035f, 0.4f, 0.5f}}; // (1.5 GB and a card of 2012)

struct Camera {
    V3 eye{0, 0, 50};
    V3 dir{0, 1, -0.3f};
    float fov = 50.f * k_deg; // vertical
    float roll = 0.f;
};
// Something that is not in the map's tiles: what is being moved, a vehicle, a person.
struct Actor {
    std::shared_ptr<Model> model;
    Mat at; // in the map's metres
    const std::vector<Mat>* meshes = nullptr;          // a vehicle: where each of its meshes is now
    const std::vector<std::uint8_t>* shown = nullptr;  // and which are seen
    const std::vector<Texture*>* texts = nullptr;
    const std::vector<float>* vals = nullptr; // of Model::vars
    std::int32_t id = 0;
    bool marked = false;
    float cabin = 0; // how light it is inside, seen from there
};
// What the script of an object of the map shows of it now
struct Live {
    std::vector<float> vals;          // of Model::vars
    std::vector<std::uint8_t> shown;  // by mesh
    std::vector<Mat> meshes;          // where each is, in the object; empty: none moves
    std::vector<Texture*> texts;      // of its [texttexture]s, and from 1000 on of Model::named
};
using LiveMap = std::unordered_map<std::int32_t, Live>;
struct Hit {
    Kind kind = Kind::none;
    std::int32_t id = 0;
    TileKey tile;
    V3 at;        // the map's metres
    float dist = 0;
};
struct Stats {
    int draws = 0, triangles = 0, instances = 0, tiles = 0;
    std::size_t mesh_bytes = 0;
};

struct TileGl {
    std::shared_ptr<TileBuild> b;
    GLuint ground_vao = 0, ground_vbo = 0, ground_ibo = 0, road_vao = 0, road_vbo = 0, road_ibo = 0;
    bool ground_wide = false, road_wide = false;
    GLsizei ground_n = 0;
    std::vector<GLuint> masks;
    std::size_t bytes = 0;
};
struct Lighting {
    bool night = false; // the lamps and windows glow
    V3 sun{-0.45f, -0.55f, 0.7f};
    float sun_power = 0.62f, sky_power = 0.55f;
    V3 horizon{0.76f, 0.83f, 0.89f}, zenith{0.33f, 0.55f, 0.82f};
};

Lighting light_at(float hour); // 0..24

class Renderer {
public:
    explicit Renderer(Textures& t) : tex_(t) {}
    bool start(std::string& error); // with a context current
    void stop();
    void size(int w, int h) { w_ = w, h_ = h; }
    int width() const { return w_; }
    int height() const { return h_; }
    void put_tile(std::shared_ptr<TileBuild> b);
    void drop_tile(TileKey k);
    void drop_tiles();
    const std::map<TileKey, TileGl>& tiles() const { return tiles_; }
    void draw(const Camera& cam, const Profile& prof, const std::vector<Actor>& actors, GLuint target);
    Hit pick(const Camera& cam, const Profile& prof, const std::vector<Actor>& actors, float px, float py);
    V3 ray(const Camera& cam, float px, float py) const; // towards that point of the screen
    bool project(const Camera& cam, const V3& p, float& px, float& py) const;
    void delete_model(Model& m);
    bool portrait(const std::shared_ptr<Model>& model, const Mat& at, bool street, int edge, std::vector<std::uint8_t>& rgba); // thumb.cpp
    const Stats& stats() const { return stats_; }

    std::unordered_set<std::int32_t> hidden_objects, hidden_splines; // the one being moved is drawn as an actor
    std::int32_t marked_object = 0, marked_spline = 0;
    TileKey marked_tile;
    bool helpers = true;
    std::shared_ptr<const LiveMap> live;
    Lighting light;
    std::vector<Lamp> lamps; // lit now: those with `reach` light what is round them (the nearest few), those with `glow` are seen; dir and spot: a cone
    int most_lamps = 8;
    struct Line {
        V3 a, b;
        std::uint32_t rgba;
    };
    std::vector<Line> lines; // drawn over everything (handles, paths)

private:
    struct Inst {
        float m[12];
        std::int32_t id;
        std::uint32_t who; // kind, tile
    };
    struct Item {
        int pass = 0;
        Texture* tex = nullptr;
        Model* model = nullptr;
        const Part* part = nullptr;
        std::uint32_t first = 0, count = 0;
        float near = 0, slide_x = 0, slide_y = 0, fade = 1, map = 0;
        bool marked = false;
    };
    struct Prog {
        GLuint id = 0;
        GLint shadow_m = -1, shadow_k = -1, mat = -1;
        GLint vp = -1, off = -1, color = -1, cut = -1, sun = -1, fog = -1, repeat = -1, size = -1, who = -1, use_mask = -1, slide = -1, map = -1;
    };
    bool upload(Model& m);
    void gather(const Camera& cam, const Profile& prof, const std::vector<Actor>& actors);
    void matrices(const Camera& cam, float far);
    void bind_instances(std::uint32_t first);
    void draw_part(const Model& m, std::uint32_t first, std::uint32_t count, std::uint32_t from, std::uint32_t many);
    void static_place();
    void use(const Prog& p, const V3& eye, float far);
    void roads(const Prog& p, int alpha, const V3& eye);
    bool sees(const V3& c, float r) const;
    Textures& tex_;
    enum : unsigned { k_ground = 1, k_lamps = 2, k_shadow = 4, k_rich = 8, k_relief = 16, k_mirror = 32 };
    Prog make(const std::string& vs, const std::string& fs, std::string& error);
    const Prog& prog(unsigned bits); // compiled when first wanted
    std::map<unsigned, Prog> progs_;
    Prog pick_, sky_, line_, glow_, cast_, copy_;
    void scene(const Camera& cam, const Profile& prof, const std::vector<Actor>& actors, unsigned bits);
    // rich.cpp: the sun's shadows, what is mirrored, and the smooth edges
    struct Cascade {
        M4 at; // from the eye of then
        V3 eye;
        bool there = false;
    };
    void shadows(const Camera& cam, const Profile& prof, const std::vector<Actor>& actors);
    void mirror(const Camera& cam, const Profile& prof, const std::vector<Actor>& actors);
    bool smooth_target(int samples);
    void drop_rich();
    Cascade cascades_[4];
    GLuint shadow_tex_ = 0, shadow_fbo_ = 0, env_tex_ = 0, env_fbo_ = 0, env_depth_ = 0, aa_fbo_ = 0, aa_color_ = 0, aa_depth_ = 0, flat_fbo_ = 0, flat_tex_ = 0;
    int shadow_n_ = 0, shadow_size_ = 0, env_face_ = 0, aa_w_ = 0, aa_h_ = 0, aa_n_ = 0;
    float shadow_far_ = 0;
    bool env_ready_ = false;
    std::uint64_t picture_ = 0;
    float plane_w_[5]{};
    bool alone_ = false; // no sky: on this colour
    V3 back_;
    V3 up_{0, 0, 0}; // (of the sides of what is mirrored; 0: upright)
    void send_lamps(const Prog& p, const Camera& cam);
    void glows(const Camera& cam);
    GLuint inst_vbo_ = 0, pick_fbo_ = 0, pick_tex_ = 0, pick_depth_ = 0;
    Stream lines_, glows_, quad_;
    std::map<TileKey, TileGl> tiles_;
    std::vector<TileKey> tile_list_;
    int w_ = 1, h_ = 1;
    M4 proj_, view_, vp_;
    V3 planes_[5];
    std::vector<Inst> inst_;
    std::vector<Item> items_;
    Stats stats_;
    std::uint64_t frame_ = 0;
    std::size_t upload_left_ = 0;
};
} // namespace feditor
