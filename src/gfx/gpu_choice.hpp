#pragma once
// Which of the PC's cards draws, and what is known of the ones that did not manage to: a notebook with two cards whose
// fast one crashes in its driver while the editor starts goes on by itself with the other (docs/GFX_BACKENDS.md).
// Kept in <exe>/gfx_gpu.txt.
#include <string>
#include <vector>

#include <dxgi1_6.h>
#include <wrl/client.h>

namespace omsi::gfx::gpu {

struct Card {
    std::string name;
    unsigned long long own_mb = 0;
    bool failed = false; // with the driver it has now
};
// The PC's cards in the order they are tried: the one chosen, the fast ones, and last the ones that failed.
bool nth(IDXGIFactory1* factory, UINT i, Microsoft::WRL::ComPtr<IDXGIAdapter1>& out);
std::vector<Card> cards();
std::string chosen();                   // "" = automatic
void choose(const std::string& name);   // from the next start on; what was known of a failure of it is forgotten
// Did this backend ("d3d12", "vulkan", "opengl") fail in a start of this version? For d3d12: with every card.
bool backend_works(const std::string& name);
void backend_chosen(const std::string& name);  // by hand: what was known of a failure of it is forgotten

// The editor's start, watched (the first renderer's only): begin before anything of a driver runs, made once the renderer
// is up, ready once pictures come out. A crash inside the driver marks the card (or the backend) at once; a process that
// just vanished is found out by the next start: at once if the renderer was being made, the second time in a row after.
void start_begin(IDXGIAdapter1* card); // null: no card yet (OpenGL, or before asking for them)
void start_made();
void start_ready();
void start_end(); // over with nothing to blame (closed by hand, or only a trial)
void start_own_crash(); // the editor's own code fell: once the renderer is up, no fault of the card
bool starting();
void card_refused(IDXGIAdapter1* card, bool fell); // no DirectX 12 device from it; fell: its driver crashed on that
// Marks the card of this start as failed and starts the editor again with another one (or the next backend).
// False: nothing left to try, or it is not in its start.
bool start_failed(const char* why);
// What failed since it was last asked, by name ("DirectX 12 (NVIDIA ...)", "Vulkan", "FSR 3.1"), to tell the user once.
std::vector<std::string> take_news();
std::string card_in_use(); // of the watched start; "" with OpenGL

// FSR 3.1 is somebody else's library: a try that ends the editor leaves it off the next time.
bool upscaler_off();
void upscaler_try();
void upscaler_fine();
void upscaler_failed();

bool driver_module(const void* address); // is this address inside a graphics driver or DirectX?

} // namespace omsi::gfx::gpu
