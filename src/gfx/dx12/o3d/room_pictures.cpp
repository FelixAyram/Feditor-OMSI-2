// The photographed rooms behind the windows (assets/rooms/rooms.dds, made by tools/room_panoramas.py), t12 of the scene
// shaders. Read and laid out for the card on the job pool the first time somebody has the rooms on, then copied once, at
// the start of a frame. Until then, or without the file, the view is null and window_hlsl.inc draws its plain rooms.

#include "gfx/dx12/hello_o3d_renderer.hpp"
#include "gfx/dx12/dx12_helpers.hpp"
#include "gfx/dx12/o3d/internal.hpp"
#include "omsi/job_system.hpp"
#include "omsi/logger.hpp"
#include "omsi/path_utf8.hpp"

#include <array>
#include <atomic>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <system_error>
#include <vector>

namespace omsi::gfx::dx12 {

struct RoomPictures {
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12Resource> tex, upload;
    std::vector<D3D12_PLACED_SUBRESOURCE_FOOTPRINT> parts;
    UINT layers = 0, mips = 0;
    enum : int { kLoading, kLoaded, kShown, kNone };
    std::atomic<int> state{kLoading}; // (the worker's until it says loaded or none)
};

namespace {

namespace fs = std::filesystem;
constexpr std::uint32_t kSlotRooms = kMirrorSrvSlot + 12u; // (after the block's last one, see wet_mirror.cpp; pipeline.cpp has it as t12)
static_assert(kSlotRooms < kSrvDescriptorCount - 32u);
constexpr DXGI_FORMAT kFormat = DXGI_FORMAT_BC1_UNORM;

fs::path rooms_file() { // beside the program, or the source's own
    wchar_t b[MAX_PATH * 4];
    const DWORD n = GetModuleFileNameW(nullptr, b, static_cast<DWORD>(std::size(b)));
    if (n == 0 || n >= std::size(b)) return {};
    std::error_code ec;
    for (fs::path d = fs::path(b).parent_path(); !d.empty(); d = d.parent_path()) {
        if (fs::path f = d / "assets" / "rooms" / "rooms.dds"; fs::exists(f, ec)) return f;
        if (d == d.parent_path()) break;
    }
    return {};
}

bool load(RoomPictures& r) {
    const fs::path file = rooms_file();
    if (file.empty()) return false;
    std::ifstream in(file, std::ios::binary);
    const std::vector<char> all((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    constexpr std::size_t kHead = 148; // "DDS ", its header, the DX10 one
    auto u32 = [&](std::size_t at) { std::uint32_t v = 0; std::memcpy(&v, all.data() + at, 4); return v; };
    if (all.size() < kHead || std::memcmp(all.data(), "DDS ", 4) != 0 || std::memcmp(all.data() + 84, "DX10", 4) != 0) return false;
    const UINT h = u32(12), w = u32(16), mips = u32(28), layers = u32(140);
    if (u32(128) != static_cast<std::uint32_t>(kFormat) || w < 4 || h < 4 || w > 4096 || h > 4096 || mips < 1 || mips > 10 || layers < 1 ||
        layers > 256 || (w >> (mips - 1)) < 4 || (h >> (mips - 1)) < 4)
        return false;
    D3D12_RESOURCE_DESC rd{};
    rd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    rd.Width = w;
    rd.Height = h;
    rd.DepthOrArraySize = static_cast<UINT16>(layers);
    rd.MipLevels = static_cast<UINT16>(mips);
    rd.Format = kFormat;
    rd.SampleDesc.Count = 1;
    const UINT count = layers * mips;
    r.parts.resize(count);
    std::vector<UINT> rows(count);
    std::vector<UINT64> row_bytes(count);
    UINT64 total = 0, need = 0;
    r.device->GetCopyableFootprints(&rd, 0, count, 0, r.parts.data(), rows.data(), row_bytes.data(), &total);
    for (UINT i = 0; i < count; ++i) need += rows[i] * row_bytes[i];
    if (need > all.size() - kHead) return false;
    const CD3DX12_HEAP_PROPERTIES own(D3D12_HEAP_TYPE_DEFAULT), up(D3D12_HEAP_TYPE_UPLOAD);
    const CD3DX12_RESOURCE_DESC buffer = CD3DX12_RESOURCE_DESC::Buffer(total);
    if (FAILED(r.device->CreateCommittedResource(&own, D3D12_HEAP_FLAG_NONE, &rd, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                                 IID_PPV_ARGS(r.tex.GetAddressOf()))) ||
        FAILED(r.device->CreateCommittedResource(&up, D3D12_HEAP_FLAG_NONE, &buffer, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
                                                 IID_PPV_ARGS(r.upload.GetAddressOf()))))
        return false;
    void* to = nullptr;
    const D3D12_RANGE none{0, 0};
    if (FAILED(r.upload->Map(0, &none, &to)) || !to) return false;
    const char* from = all.data() + kHead;
    for (UINT i = 0; i < count; ++i)
        for (UINT y = 0; y < rows[i]; ++y, from += row_bytes[i])
            std::memcpy(static_cast<char*>(to) + r.parts[i].Offset + static_cast<std::size_t>(y) * r.parts[i].Footprint.RowPitch, from,
                        static_cast<std::size_t>(row_bytes[i]));
    r.upload->Unmap(0, nullptr);
    r.layers = layers;
    r.mips = mips;
    return true;
}

} // namespace

void bind_room_pictures(HelloO3dRenderer::Impl& d) {
    if (!d.device || !d.srv_heap) return;
    const RoomPictures* r = d.room_pictures.get();
    const bool there = r && r->state.load(std::memory_order_acquire) == RoomPictures::kShown;
    D3D12_SHADER_RESOURCE_VIEW_DESC sv{};
    sv.Format = kFormat;
    sv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
    sv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    sv.Texture2DArray.MipLevels = there ? r->mips : 1u;
    sv.Texture2DArray.ArraySize = there ? r->layers : 1u;
    d.device->CreateShaderResourceView(there ? r->tex.Get() : nullptr, &sv,
                                       offset_cpu_handle(d.srv_heap->GetCPUDescriptorHandleForHeapStart(), d.srv_stride, kCbvDescriptorCount + kSlotRooms));
}

void upload_room_pictures(HelloO3dRenderer::Impl& d, ID3D12GraphicsCommandList* cmd) {
    if (!d.room_pictures) {
        if (!d.gfx.window_rooms || !d.device) return;
        d.room_pictures = std::make_shared<RoomPictures>();
        d.room_pictures->device = d.device;
        omsi::JobSystem::global().submit(
            [r = d.room_pictures]() {
                bool ok = false;
                try {
                    ok = load(*r);
                } catch (...) { // (no memory: the drawn rooms stay)
                }
                if (!ok) omsi::log::warn("window rooms: assets/rooms/rooms.dds is missing or cannot be used, the rooms are drawn plain");
                r->state.store(ok ? RoomPictures::kLoaded : RoomPictures::kNone, std::memory_order_release);
            },
            omsi::JobSystem::Priority::Low);
        return;
    }
    RoomPictures& r = *d.room_pictures;
    if (!cmd || r.state.load(std::memory_order_acquire) != RoomPictures::kLoaded) return;
    if (d.queue && d.fence) { // (the frames under way may read the view that is about to change: once, let them finish)
        const UINT64 v = d.fence_value++;
        if (SUCCEEDED(d.queue->Signal(d.fence.Get(), v)) && d.fence->GetCompletedValue() < v) d.fence->SetEventOnCompletion(v, nullptr);
    }
    for (UINT i = 0; i < static_cast<UINT>(r.parts.size()); ++i) {
        D3D12_TEXTURE_COPY_LOCATION from{}, to{};
        from.pResource = r.upload.Get();
        from.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        from.PlacedFootprint = r.parts[i];
        to.pResource = r.tex.Get();
        to.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        to.SubresourceIndex = i;
        cmd->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
    }
    const auto b = dx12_transition_barrier(r.tex.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    cmd->ResourceBarrier(1, &b);
    d.lod_graveyard.emplace_back(d.lod_frame_counter + 8u, std::move(r.upload));
    r.upload.Reset();
    r.parts.clear();
    r.state.store(RoomPictures::kShown, std::memory_order_release);
    bind_room_pictures(d);
    omsi::log::info("window rooms: " + std::to_string(r.layers) + " photographed rooms");
}

} // namespace omsi::gfx::dx12
