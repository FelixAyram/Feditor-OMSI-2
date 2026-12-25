#pragma once
// The editor's window on the second monitor: panels, the second view, or both (docs/MONITORES.md).
// There is one ImGui context. What goes there lives in a far corner of its plane (x from kX on): the main window draws
// it outside its picture, and the second one draws the same lists moved back. While an Area is alive the "main
// viewport" is that corner, so windows, popups and tooltips made meanwhile stay on it.
#include "imgui.h"

struct GLFWwindow;
struct ID3D12DescriptorHeap;
namespace omsi::gfx::dx12 { class HelloO3dRenderer; }

namespace omsi::ui::second {

inline constexpr float kX = 16384.f;

void init(GLFWwindow* main, gfx::dx12::HelloO3dRenderer& renderer, ID3D12DescriptorHeap* ui_textures);
void shutdown();
bool possible();   // DirectX 12 (the OpenGL picture has one window)
void begin_frame(); // before ImGui::NewFrame: opens / closes it as chosen, and its mouse
void backdrop();    // first thing of the frame's interface
void present();     // after the renderer's picture

bool on();
bool tools(); // the side panels are there
bool view();  // the second view is there

class Area {
  public:
    explicit Area(bool there);
    ~Area();
    Area(const Area&) = delete;
    Area& operator=(const Area&) = delete;

  private:
    bool on_ = false;
    ImVec2 keep_[4];
};

struct Rect {
    ImVec2 pos, size;
};
Rect left_panel(), inspector(), view_area(); // where each goes there

void menu(); // Vista > Monitores
bool& view_window(); // the second view, floating on the main window

} // namespace omsi::ui::second
