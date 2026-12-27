#pragma once
// NVIDIA DLSS, for whoever puts it there: nothing of NVIDIA's is part of this program or comes with it. The user downloads
// Streamline (NVIDIA's own loader) and leaves four files beside the program: sl.interposer.dll, sl.common.dll, sl.dlss.dll and
// nvngx_dlss.dll. They are loaded only on an NVIDIA card and once DLSS is chosen in Ajustes, by the way Streamline documents for
// programs that do not link it (docs/ProgrammingGuideManualHooking.md there). Never tried on an RTX card: experimental.
//
// Everything here says no with a reason (Spanish, for i18n::tr_lit; "" = fine) and leaves the picture to FSR.

#include "gfx/upscale.hpp"

#include <dxgi1_6.h>

namespace omsi::gfx::streamline {

// The card the renderer draws with, told once it is known. native: Windows' own Direct3D 12 (not Vulkan or software).
void set_card(unsigned vendor, bool native);
// What is lacking before anything is loaded.
const char* missing();
// Is it the files that are lacking? (then a link to them helps)
bool files_missing();

// Loads and starts it; chain is wrapped (Streamline has to see each Present). The card idle, no frame being recorded.
const char* start(ID3D12Device* device, IDXGIAdapter1* adapter, Microsoft::WRL::ComPtr<IDXGISwapChain3>& chain);
// Runs already, for another renderer? (it takes one device: the first)
bool taken(ID3D12Device* device);
// The chain as it was, and everything let go; not started again in this run of the program. Before the device goes, the card idle
// and no Upscaler of it left.
void stop(ID3D12Device* device, Microsoft::WRL::ComPtr<IDXGISwapChain3>& chain);

// Null: not for these sizes, or not started. Render at the window's size is DLAA.
std::unique_ptr<upscale::Upscaler> make(UINT scene_w, UINT scene_h, UINT window_w, UINT window_h);

} // namespace omsi::gfx::streamline
