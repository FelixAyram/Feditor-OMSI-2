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
bool none_works();                      // every card failed under DirectX 12: automatic starts with the next backend

// The start, watched: begin before the device is made, ready once pictures come out. A start that never gets there
// twice in a row, or a crash inside the driver, marks the card.
void start_begin(IDXGIAdapter1* card);
void start_ready();
bool starting();
// Marks the card of this start as failed and starts the editor again with another one (or the next backend).
// False: nothing left to try, or it is not in its start.
bool start_failed(const char* why);
bool driver_module(const void* address); // is this address inside a graphics driver or DirectX?

} // namespace omsi::gfx::gpu
