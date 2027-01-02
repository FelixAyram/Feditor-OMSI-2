#pragma once
// Changing the map with the fingers. Every change is a new copy of the tiles it touches; the old copies are the undo.
#include "engine/engine.hpp"

#include <functional>

namespace feditor {
enum class Tool { look, place, street, join, cross, raise, lower, smooth, level };
class Editor : public Fingers {
public:
    explicit Editor(Engine& e) : e_(e) {}
    struct Selected {
        Kind kind = Kind::none;
        std::int32_t id = 0;
        TileKey tile;
        std::string file, name; // what it is, for the user
        V3 at;
        float yaw = 0, pitch = 0, bank = 0, length = 0, radius = 0, height = 0;
        bool movable = false;
    };
    // what the user picked; kind none: nothing
    const Selected& selected() const { return sel_; }
    void select(const Hit& h);
    void clear();

    Tool tool = Tool::look;
    std::string place_file; // relative to the OMSI folder: what a tap puts (place) or the street drawn
    float brush = 12.f, strength = 1.f; // metres; metres a second
    bool turning = false; // a finger on what is selected turns it instead of moving it
    bool snap = true; // streets join the ends nearby

    bool move_by(float dx, float dy, float dz);
    bool turn_by(float yaw, float pitch = 0, float bank = 0);
    bool erase();
    bool duplicate();
    bool put_object(const std::string& file, float x, float y, float yaw = 0); // on the ground of that place
    bool put_street(const std::string& file, V3 a, float heading, V3 b, std::int32_t prev = 0); // an arc from a to b
    bool set_street(float length, float radius, float grad0, float grad1);
    bool set_labels(const std::vector<std::string>& s);
    bool align_ground(bool on);
    bool fill(); // the gap between the free end of the street picked and the nearest street ahead of it

    // the tool `join`: the end tapped first, and what went wrong with the second
    struct Join {
        bool from = false;
        int n = 0;
        std::string why; // "type", "street", "tight"
    };
    Join join;
    void join_from_selected();

    // Crossings (gen/cross.cpp, with the PC's generator): made where a tap says, and again when an option changes.
    struct Crossing {
        int n = 0; // counts the answers
        bool there = false, ok = false, posts = true;
        std::string why, options; // options: "kind=1;corner=8;..."
        int arms = 0, lanes = 0, walks = 0;
        V3 at;
    };
    Crossing crossing;
    std::function<void(Editor&)> make_crossing; // at crossing.at, with its options
    std::function<std::string(const fs::path&)> crossing_note; // the options a crossing was made with; "": not one of ours
    void cross_at(V3 p, const Hit& h);
    void cross_options(const std::string& o);
    fs::path scene_omsi() { return e_.scene().omsi(); }
    static void drop_object(om::MapTileData& t, std::int32_t id);
    static void drop_street(om::MapTileData& t, std::int32_t id);
    static void put_in(om::MapTileData& t, om::MapObjectInst o);

    bool can_undo() const { return !undo_.empty(); }
    bool can_redo() const { return !redo_.empty(); }
    bool undo();
    bool redo();
    std::size_t changed() const { return dirty_.size(); }
    std::uint64_t edits() const { return edits_; }

    // Saves the changed tiles in the game's format, each after a copy of the file as it was.
    bool save(std::string& error, std::string& backup_dir);
    // The unsaved work in the app's own folder, and back
    bool keep_draft(const fs::path& dir);
    bool load_draft(const fs::path& dir);
    int draft_state(const fs::path& dir) const; // 0 none, 1 there is one, 2 and the map's files have changed since

    bool touch(const Touch& t) override;
    void tap(float x, float y) override;
    void hold(float x, float y) override;
    void before_draw(float dt) override;

private:
    friend struct Crosser;
    struct State {
        std::shared_ptr<const om::MapTileData> data;
        std::shared_ptr<const std::vector<float>> heights;
    };
    struct Step {
        std::map<TileKey, State> before, after;
        Selected sel_before, sel_after;
    };
    struct Change { // one edit being made: copies of the tiles it touches
        Editor& ed;
        Step step;
        std::map<TileKey, std::shared_ptr<om::MapTileData>> data;
        std::map<TileKey, std::shared_ptr<std::vector<float>>> heights;
        explicit Change(Editor& e) : ed(e) { step.sel_before = e.sel_; }
        om::MapTileData& tile(TileKey k);
        std::vector<float>& ground(TileKey k);
        void commit();
    };
    void apply(const std::map<TileKey, State>& s);
    void refresh(); // sel_ from the tile as it is now
    std::int32_t new_id();
    bool set_place(float x, float y, float z, bool has_z, float yaw, float pitch, float bank);
    void show_moving();
    void ring(V3 c, float radius, std::uint32_t colour);
    void brush_at(float x, float y, float dt);
    std::string relative(const fs::path& p) const;
    // the free end of a street's line, or a mouth of a crossing (snap.cpp)
    struct Joint {
        V3 at;
        float out = 0, mid = 0; // the way a street goes on from there; the middle of its lanes, to the right of that
        int type = -1; // what its lanes carry
        std::int32_t id = 0; // the street's; 0 a crossing's
        bool start = false; // it is that street's start
    };
    std::vector<Joint> joints(float x, float y, float reach, std::int32_t but) const;
    bool joint_near(float x, float y, float reach, Joint& out, std::int32_t but = 0) const;
    bool street_near(float x, float y, float reach, V3& at, float& heading, std::int32_t but = 0) const;
    bool path_near(float x, float y, float reach, V3& at, float& heading, std::int32_t but = 0) const;
    V3 street_from(const Joint& j, const fs::path& sli, bool arrives) const;
    bool snap_object(const fs::path& sco, std::int32_t id, V3& at, float& yaw, bool fresh);
    static std::vector<om::SplineInst> lay(V3 a, float heading, bool any_heading, V3 b, const Joint* to);
    bool put_streets(const std::string& file, std::vector<om::SplineInst> v, float end_z, std::int32_t prev, std::int32_t next);
    std::vector<Joint>& ends(); // the free ends around what is looked at
    void join_at(float x, float y);
    std::vector<Joint> ends_;
    Joint join_a_;
    std::uint64_t ends_edit_ = ~0ull;
    V3 ends_at_;
    int ends_age_ = 0;
    std::int32_t cross_made_ = 0; // the crossing shown
    TileKey cross_made_tile_;
    std::uint64_t cross_edit_ = 0; // edits() when the crossing shown was made: still the last step
    std::int32_t cross_old_ = 0; // the one it takes the place of
    TileKey cross_old_tile_;
    std::vector<om::SplineInst> laid_; // what is being drawn
    bool joined_ = false, snapped_ = false;
    Joint joint_; // where its end goes
    V3 snap_mark_;
    Engine& e_;
    Selected sel_;
    std::vector<Step> undo_, redo_;
    std::set<TileKey> dirty_;
    std::uint64_t edits_ = 0;
    std::int32_t next_id_ = 0;
    // dragging
    enum class Drag { none, move, turn, end, brush, street } drag_ = Drag::none;
    int finger_ = -1;
    V3 from_, off_, now_at_;
    float from_yaw_ = 0, now_yaw_ = 0, px_ = 0, py_ = 0;
    bool moved_ = false;
    std::unique_ptr<Change> stroke_;
    om::SplineInst ghost_spline_; // the street being stretched
    V3 street_a_;
    float street_heading_ = 0;
    bool street_free_ = true; // its first point joins nothing: the heading is that of the finger
    std::int32_t street_prev_ = 0;
    V3 handle_;
    bool has_handle_ = false;
};
} // namespace feditor
