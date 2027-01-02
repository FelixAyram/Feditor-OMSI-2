#pragma once
// Changing the map with the fingers. Every change is a new copy of the tiles it touches; the old copies are the undo.
#include "engine/engine.hpp"

namespace feditor {
enum class Tool { look, place, street, raise, lower, smooth, level };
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
    void brush_at(float x, float y, float dt);
    std::string relative(const fs::path& p) const;
    bool street_end_near(float x, float y, float reach, V3& at, float& heading, std::int32_t& id) const;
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
    om::SplineInst ghost_spline_; // the street being drawn or stretched
    V3 street_a_;
    float street_heading_ = 0;
    bool street_free_ = true; // its first point joins nothing: the heading is that of the finger
    std::int32_t street_prev_ = 0;
    V3 handle_;
    bool has_handle_ = false;
};
} // namespace feditor
