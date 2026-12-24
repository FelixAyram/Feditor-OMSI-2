#pragma once
// Video memory taken without holding the picture up. Asked for the usual way, Windows finds room for it - on a full card
// by writing other memory out - while the driver keeps every other thread waiting, the one that draws too (20-97 ms for
// each 64 MB). Made without memory first and given it by the paging queue, only the thread that asked waits.
#include <d3d12.h>
#include <wrl/client.h>

namespace omsi::gfx::dx12 {
constexpr UINT kNotResident = 0x800; // D3D12_HEAP_FLAG_CREATE_NOT_RESIDENT (an older Windows refuses it)

inline bool make_resident_waiting(ID3D12Device* device, ID3D12Pageable* what) {
    ID3D12Pageable* const list[] = {what};
    Microsoft::WRL::ComPtr<ID3D12Device3> d3;
    Microsoft::WRL::ComPtr<ID3D12Fence> fence;
    if (SUCCEEDED(device->QueryInterface(IID_PPV_ARGS(d3.GetAddressOf()))) &&
        SUCCEEDED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(fence.GetAddressOf()))) &&
        SUCCEEDED(d3->EnqueueMakeResident(D3D12_RESIDENCY_FLAG_NONE, 1, list, fence.Get(), 1)))
        return SUCCEEDED(fence->SetEventOnCompletion(1, nullptr)); // (no event: returns when it is there)
    return SUCCEEDED(device->MakeResident(1, list));
}
} // namespace omsi::gfx::dx12
