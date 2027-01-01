#pragma once

#include <cstdint>
#include <filesystem>
#include <string>

namespace omsi::editor {

enum class SfxCue : std::uint8_t {
    StonePlace = 0,  // place / dup / paste SCO
    PebbleSoft,      // delete SCO
    WoodThud,        // release G
    GravelScrape,    // release R
    WoodClick,       // place .sli / SA apply / path snap
    Hint,            // reminder confirm (Kenney soft)
    UiClick,         // button / tab / checkbox
    UndoWhoosh,      // undo (redo via pitch_mul)
    Error,           // bind fail / no parent SA
    StreamTick,      // tile stream ready
    PhoneTap,        // the game's phone (tools/phone_sounds): a finger on the glass
    PhoneKey,        // a key of its keyboard
    PhoneSlide,      // one screen gives way to another
    PhoneNotice,     // a notice
    PhoneLock,       // taken out, put away
    RefuseLift,      // the refuse lorry (tools/refuse_sounds): its lift goes up
    RefuseDown,      // and comes down
    RefuseKnock,     // a bin knocked empty into it
    RefusePress,     // the plate that presses it
    BagSoft,         // a rubbish bag falls on the ground
    BagIn,           // and into the lorry
    LeafHit,         // the bus runs into leaves (tools/leaf_sounds)
    LeafSnap,        // and into a stem
    Count
};

// 2D editor cues via miniaudio (not SoundRuntime / bus). Pool + per-cue cooldown.
class EditorSfx {
public:
    EditorSfx() = default;
    ~EditorSfx();
    EditorSfx(const EditorSfx&) = delete;
    EditorSfx& operator=(const EditorSfx&) = delete;

    bool init(const std::filesystem::path& assets_dir);
    void shutdown();

    // Switch pack under assets/editor_sfx/packs/<id>/ (fallback: root). Empty → "blocky".
    bool set_pack(const std::string& pack_id);
    [[nodiscard]] const std::string& pack() const { return pack_; }

    void set_enabled(bool on) { enabled_ = on; }
    [[nodiscard]] bool enabled() const { return enabled_; }
    void set_volume(float v01); // 0..1 (Vista slider 0–100)
    [[nodiscard]] float volume() const { return volume_; }

    // pan: -0.4..0.4 from screen X. pitch_mul: e.g. redo ≈ 1.04 (+1 semitone-ish).
    void play(SfxCue cue, float pan = 0.f, float pitch_mul = 1.f, float vol_mul = 1.f);
    // At a volume of its own (0..1), whatever the editor's sounds are set to
    void play_own(SfxCue cue, float vol01, float pitch_mul = 1.f);

    // Leaves along the bus's sides, a loop: called every frame with how loud (0..1), its pitch and its side. It goes quiet
    // by itself when the calls stop (a menu, the bus gone).
    void brush(float vol01, float pitch, float pan);

private:
    void resolve_paths_();
    void start_(SfxCue cue, float pan, float pitch_mul, float vol, double cool);

    bool ready_ = false;
    bool enabled_ = true;
    float volume_ = 0.7f;
    void* engine_ = nullptr; // ma_engine*
    std::filesystem::path assets_root_{};
    std::string pack_ = "blocky";
    std::filesystem::path paths_[static_cast<int>(SfxCue::Count)]{};
    double last_play_s_[static_cast<int>(SfxCue::Count)]{};
};

} // namespace omsi::editor
