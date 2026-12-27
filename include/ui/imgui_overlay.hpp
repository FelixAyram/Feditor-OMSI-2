#pragma once

#include <filesystem>
#include <functional>

#include <d3d12.h>

struct GLFWwindow;
struct HWND__;
struct ImFont;

namespace omsi::gfx::dx12 {
class HelloO3dRenderer;
}

namespace omsi::ui {

// Loaded editor fonts (nullptr if the atlas fell back to the default font).
[[nodiscard]] ImFont* ui_font_body();
[[nodiscard]] ImFont* ui_font_strong();
[[nodiscard]] ImFont* ui_font_title();
// A language (ui::i18n::Lang) by its own name, or by its English one when no font of this PC has its letters.
[[nodiscard]] const char* ui_lang_name(int lang);
// UI polish layer: soft click sound hook (0 = control clicked, 1 = popup / menu opened) and on/off switches for the
// window fade + slide, drop shadows and click ripples, and for the sounds.
void set_ui_sound_hook(std::function<void(int)> fn);
void set_ui_polish(bool animations, bool sounds);
// UI automation (OMSI_UI_SCRIPT / OMSI_UI_SHOTS): how to save a screenshot and how to close the app.
void set_ui_auto_hooks(std::function<void(const std::filesystem::path&)> shot, std::function<void()> quit);
[[nodiscard]] bool ui_auto_active();
// A script step queued while the editor runs (same syntax as an OMSI_UI_SCRIPT line, e.g. "vk ctrl+z", "click 900 500");
// from the first one on the keys and the pointer are the script's. ui_auto_idle: every queued step is done.
void ui_auto_push(const std::string& line);
[[nodiscard]] bool ui_auto_idle();

// Dear ImGui overlay for DX12 + GLFW (GLFW_NO_API) tools.
// Layout: ImGui::SameLine, BeginTable/BeginMenuBar, PushStyleVar(ImGuiStyleVar_*).
// For CSS-like retained UI see RmlUi (future); ImGui is immediate-mode editor standard.
class ImGuiOverlay {
public:
    using BuildFn = std::function<void()>;

    ImGuiOverlay() = default;
    ~ImGuiOverlay();

    ImGuiOverlay(const ImGuiOverlay&) = delete;
    ImGuiOverlay& operator=(const ImGuiOverlay&) = delete;

    bool initialize(GLFWwindow* window, gfx::dx12::HelloO3dRenderer& renderer);
    bool initialize_win32(HWND__* hwnd, gfx::dx12::HelloO3dRenderer& renderer);
    void shutdown();
    void begin_frame();
    void end_frame_and_build();
    void set_build_fn(BuildFn fn);
    void render_dx12(ID3D12GraphicsCommandList* command_list);
    void render_gl(); // OpenGL backend (the current GL context draws the UI)
    bool alloc_srv(D3D12_CPU_DESCRIPTOR_HANDLE* cpu, D3D12_GPU_DESCRIPTOR_HANDLE* gpu);

    [[nodiscard]] bool active() const { return active_; }
    [[nodiscard]] bool wants_capture_mouse() const;
    [[nodiscard]] bool wants_capture_keyboard() const;
    [[nodiscard]] bool wants_text_input() const;

private:
    struct State;

    bool active_ = false;
    BuildFn build_fn_;
    State* state_ = nullptr;
};

} // namespace omsi::ui
