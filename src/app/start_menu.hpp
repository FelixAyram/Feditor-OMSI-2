#pragma once
// What is seen first: the map explorer by itself, with the settings, and no map and no editor behind it. Nothing of a map
// is read until one is chosen; then the window, the renderer and the interface made here go on into the editor, so the
// graphics are started once and not twice. Closing the explorer without choosing opens OMSI's empty template, as before.

#include <cstddef>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>

#include "omsi/map_geo_tools.hpp"

struct GLFWwindow;

namespace omsi::gfx::dx12 {
class HelloO3dRenderer;
}
namespace omsi::ui {
class EditorSidePanel;
class ImGuiOverlay;
}

namespace omsi::app {

// A window with its graphics up, handed from the start menu to the editor. The renderer and the overlay stay where they
// are in memory: each keeps the other's address.
struct WarmEditor {
    GLFWwindow* window = nullptr;
    std::unique_ptr<gfx::dx12::HelloO3dRenderer> renderer;
    std::unique_ptr<ui::ImGuiOverlay> overlay;

    WarmEditor();
    ~WarmEditor(); // closes whatever was not taken out of it
    WarmEditor(const WarmEditor&) = delete;
    WarmEditor& operator=(const WarmEditor&) = delete;
};

struct StartPick {
    enum class Kind {
        Quit, // the window was closed, or the graphics could not be started (rc says which)
        Map,  // global_cfg and the rest
        None, // closed without choosing
    } kind = Kind::Quit;
    int rc = 0;
    std::filesystem::path global_cfg;
    std::filesystem::path omsi_root; // "" = the one it was opened with
    std::size_t entry = 0;
    bool view_only = false;
    bool play = false;                // «Conducir»: the ways of playing, once the map is there
    std::function<void(ui::EditorSidePanel&)> session; // what Ajustes has for this time only (traffic, collisions)
    std::shared_ptr<WarmEditor> warm; // null when the editor has to make its own
};

// Is it wanted? Not in the scripted tests and measures, nor when an AI may connect (it talks to the editor, which has to be
// there), nor with FEDITOR_START_TEMPLATE=1, the way it was before.
[[nodiscard]] bool start_menu_wanted();

// map_hub's context and its open explorer are the caller's. tex_max_256: OMSI's own option, for who never chose one here.
[[nodiscard]] StartPick run_start_menu(const std::filesystem::path& omsi_root, bool tex_max_256,
                                       const std::function<void(float, const std::string&)>& boot_progress);

// The saved preferences as a session begins with them: what suits this PC on the very first run, and the changes of
// default that each version makes once.
[[nodiscard]] map::EditorUiSettings load_start_settings(const std::filesystem::path& map_root);

} // namespace omsi::app
