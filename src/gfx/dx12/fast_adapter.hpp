#pragma once
// The PC's cards, the fast one first: a notebook with two of them lists the one inside the processor before the other.
// The one chosen by hand goes before all, the ones that failed last (gpu_choice.hpp).
#include "gfx/gpu_choice.hpp"

namespace omsi::gfx {

inline bool fast_adapter(IDXGIFactory1* factory, const UINT i, Microsoft::WRL::ComPtr<IDXGIAdapter1>& out) { return gpu::nth(factory, i, out); }

} // namespace omsi::gfx
