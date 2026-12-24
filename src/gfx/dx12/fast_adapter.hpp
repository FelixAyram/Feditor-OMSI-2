#pragma once
// The PC's cards, the fast one first: a notebook with two of them lists the one inside the processor before the other.
// (Windows before 10 1803 cannot say which is which: its own order)
#include <dxgi1_6.h>
#include <wrl/client.h>

namespace omsi::gfx {

inline bool fast_adapter(IDXGIFactory1* factory, const UINT i, Microsoft::WRL::ComPtr<IDXGIAdapter1>& out) {
    out.Reset();
    Microsoft::WRL::ComPtr<IDXGIFactory6> f6;
    if (SUCCEEDED(factory->QueryInterface(IID_PPV_ARGS(f6.GetAddressOf()))))
        return SUCCEEDED(f6->EnumAdapterByGpuPreference(i, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(out.GetAddressOf())));
    return SUCCEEDED(factory->EnumAdapters1(i, out.GetAddressOf()));
}

} // namespace omsi::gfx
