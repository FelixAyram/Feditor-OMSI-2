#pragma once
// The second 3D view: the scene from a camera of its own (from above and orthographic, a side, or free), in a window
// or over the second monitor (ui/second_window.hpp).
namespace omsi::gfx::dx12 { class HelloO3dRenderer; }
namespace omsi::input { struct LunaCamera; }

namespace omsi::ui {
class ImGuiOverlay;
namespace second {
// Once per frame, inside the interface. `main`: the editor's camera, the one it follows.
void draw_view(gfx::dx12::HelloO3dRenderer& renderer, ImGuiOverlay& overlay, const input::LunaCamera& main);
// The interface is going away (another map is opened in the same process): its places for pictures are no longer ours.
void forget_view(gfx::dx12::HelloO3dRenderer* renderer);
}
} // namespace omsi::ui
