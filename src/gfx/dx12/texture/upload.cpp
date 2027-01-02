#include "gfx/gl/gl_dx12_hooks.hpp"
#include <functional>
#include "gfx/dx12/dx12_texture.hpp"
#include "gfx/dx12/gpu_slow.hpp"
#include "gfx/dx12/gpu_resident.hpp"
#include "gfx/dx12/texture/internal.hpp"
#include "gfx/dx12/texture/bc7_encode.hpp"
#include "gfx/dx12/common/dx12_common.hpp"
#include "gfx/dx12/dx12_helpers.hpp"
#include "omsi/logger.hpp"

#include <objbase.h>
#include <wincodec.h>

#include <dxgi1_6.h>

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <thread>
#include <chrono>
#include <cstdlib>
#include <mutex>
#include <cctype>
#include <cmath>
#include <cwchar>
#include <cwctype>
#include <cstring>
#include <fstream>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#pragma comment(lib, "windowscodecs.lib")

namespace omsi::gfx::dx12 {

namespace {
std::atomic<std::uint32_t> g_texture_max_edge{0};
}

void set_texture_max_edge(std::uint32_t px) { g_texture_max_edge.store(px); }
namespace {
std::atomic<std::uint32_t> g_texture_mip_skip{0};
}
void set_texture_mip_skip(std::uint32_t n) { g_texture_mip_skip.store(n); }
std::uint32_t texture_mip_skip() { return g_texture_mip_skip.load(); }
namespace {
thread_local int t_tex_of = 0; // 0: anything, 1: a vehicle, 2: the bus one drives
std::mutex g_whole_mu;
std::wstring g_whole_vehicle; // "\\vehicles\\<folder>\\", lower case
// "\\vehicles\\<folder>\\" of a file below it (empty: none)
std::wstring vehicle_folder_of(const std::filesystem::path& p) {
    std::wstring s = p.native();
    for (wchar_t& c : s) c = c == L'/' ? L'\\' : static_cast<wchar_t>(std::towlower(c));
    const auto at = s.find(L"\\vehicles\\");
    if (at == std::wstring::npos) return {};
    const auto end = s.find(L'\\', at + 10);
    return end == std::wstring::npos ? std::wstring{} : s.substr(at, end - at + 1);
}
int texture_class(const std::filesystem::path& p) {
    const auto f = vehicle_folder_of(p);
    if (f.empty()) return 0;
    std::lock_guard<std::mutex> lk(g_whole_mu);
    return f == g_whole_vehicle ? 2 : 1;
}
} // namespace
void set_texture_whole_vehicle(const std::filesystem::path& any_file) {
    auto f = any_file.empty() ? std::wstring{} : vehicle_folder_of(any_file);
    std::lock_guard<std::mutex> lk(g_whole_mu);
    g_whole_vehicle = std::move(f);
}
bool texture_kept_whole(const std::filesystem::path& path) { return texture_class(path) == 2; }
TextureOf::TextureOf(const std::filesystem::path& path) : was_(t_tex_of) { t_tex_of = texture_class(path); }
TextureOf::~TextureOf() { t_tex_of = was_; }
std::uint32_t texture_max_edge() {
    const std::uint32_t e = g_texture_max_edge.load();
    return e == 0 || t_tex_of == 2 ? 0u : t_tex_of == 1 ? (std::max)(e, 1024u) : e;
}
namespace {
thread_local bool t_ignore_max_edge = false;
}
void set_thread_ignore_texture_max_edge(bool on) { t_ignore_max_edge = on; }

// (o3d/draw.cpp: staging buffers used again instead of made and faulted in for every texture)
Microsoft::WRL::ComPtr<ID3D12Resource> pool_acquire_buffer(ID3D12Device* device, D3D12_HEAP_TYPE heap, UINT64 size,
                                                          D3D12_RESOURCE_STATES create_state,
                                                          D3D12_RESOURCE_STATES final_state,
                                                          D3D12_RESOURCE_STATES* cur_state);
void pool_retire_buffer(Microsoft::WRL::ComPtr<ID3D12Resource>&& r);

namespace {
// Video memory for the textures in blocks of 65 MB (three 2048 x 2048 with their mips), one behind the other. A resource with memory of its own is a
// kernel call each that holds up every other thread of the driver; a place in a block is next to nothing. A block
// lives as long as a texture in it (each holds it as private data).
struct TexBlock final : IUnknown {
    std::atomic<ULONG> refs{1};
    Microsoft::WRL::ComPtr<ID3D12Heap> heap;
    ID3D12Device* device = nullptr; // (compared only)
    UINT64 used = 0;
    // what its textures left behind: used again after a while (a frame on its way may still read there)
    struct Hole {
        UINT64 at, size;
        std::chrono::steady_clock::time_point since;
    };
    std::vector<Hole> holes;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override {
        if (iid != __uuidof(IUnknown)) return *out = nullptr, E_NOINTERFACE;
        *out = this;
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
    ULONG STDMETHODCALLTYPE Release() override;
};
constexpr UINT64 kTexBlockBytes = 65ull << 20;
constexpr std::size_t kOpenBlocks = 4; // (blocks with room left: a small texture fills what a big one left over)
constexpr std::size_t kSpareBlocks = 2;
std::atomic<bool> g_uneven_bc{false}; // the card takes packed textures of any size, not only whole blocks of 4 x 4
std::atomic<int> g_pressure{0}; // how full the video memory is (see texture_pressure)
// (a full card: 65 MB less lying ready)
std::size_t spare_blocks() { return g_pressure.load() > 0 ? 1u : kSpareBlocks; }
std::atomic<std::uint64_t> g_blocks_alive{0};
constexpr GUID kTexBlockGuid = {0x5b1c3f0e, 0x7a0d, 0x4c52, {0x9f, 0x31, 0x6e, 0x2a, 0x84, 0xd0, 0x17, 0xc9}};
std::mutex g_block_mu; // (never freed at exit: the maker thread may be waiting on them)
std::condition_variable& block_cv() {
    static auto* cv = new std::condition_variable();
    return *cv;
}
struct BlockStore {
    Microsoft::WRL::ComPtr<ID3D12Device> device;
    std::vector<Microsoft::WRL::ComPtr<TexBlock>> open, spare;
};
std::mutex g_hole_mu; // (taken after g_block_mu where both are)
// Every block with holes in it, and the bytes of them (g_hole_mu held).
std::vector<TexBlock*>& holed() {
    static auto* v = new std::vector<TexBlock*>();
    return *v;
}
std::atomic<std::uint64_t> g_hole_bytes{0};
// A texture's place in its block: it holds the block, and leaves a hole when the texture goes.
struct TexPlace final : IUnknown {
    std::atomic<ULONG> refs{1};
    Microsoft::WRL::ComPtr<TexBlock> block;
    UINT64 at = 0, size = 0;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override {
        if (iid != __uuidof(IUnknown)) return *out = nullptr, E_NOINTERFACE;
        *out = this;
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG n = --refs;
        if (n == 0) {
            {
                std::lock_guard<std::mutex> lk(g_hole_mu);
                auto& h = block->holes;
                if (h.empty()) holed().push_back(block.Get());
                UINT64 a = at, z = at + size;
                g_hole_bytes.fetch_add(size);
                for (std::size_t i = 0; i < h.size();) // (joined with its neighbours)
                    if (h[i].at + h[i].size == a || z == h[i].at) {
                        a = (std::min)(a, h[i].at);
                        z = (std::max)(z, h[i].at + h[i].size);
                        h[i] = h.back();
                        h.pop_back();
                    } else {
                        ++i;
                    }
                h.push_back({a, z - a, std::chrono::steady_clock::now()});
            }
            block.Reset(); // (outside the lock: the block may go with it)
            delete this;
        }
        return n;
    }
};
// A hole for so many bytes: the smallest one that does
Microsoft::WRL::ComPtr<TexBlock> take_hole(ID3D12Device* device, UINT64 size, UINT64 step, UINT64& at);
BlockStore& blocks() {
    static auto* b = new BlockStore();
    return *b;
}
Microsoft::WRL::ComPtr<TexBlock> make_block(ID3D12Device* device, const bool ahead = false) {
    const GpuSlow slow(ahead ? "texture block ahead" : "texture block", kTexBlockBytes);
    D3D12_HEAP_DESC hd{};
    hd.SizeInBytes = kTexBlockBytes;
    hd.Properties = CD3DX12_HEAP_PROPERTIES(D3D12_HEAP_TYPE_DEFAULT);
    hd.Alignment = D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT;
    Microsoft::WRL::ComPtr<TexBlock> nb;
    nb.Attach(new TexBlock());
    g_blocks_alive.fetch_add(1);
    nb->device = device;
    // (0x1000 = CREATE_NOT_ZEROED: every texel is written; an older Windows does not know it)
    if (ahead) {
        hd.Flags = static_cast<D3D12_HEAP_FLAGS>(D3D12_HEAP_FLAG_ALLOW_ONLY_NON_RT_DS_TEXTURES | 0x1000u | kNotResident);
        HRESULT made = E_FAIL;
        {
            const GpuSlow call("texture block, the call", kTexBlockBytes);
            made = device->CreateHeap(&hd, IID_PPV_ARGS(nb->heap.ReleaseAndGetAddressOf()));
        }
        if (SUCCEEDED(made) && make_resident_waiting(device, nb->heap.Get())) return nb;
    }
    for (const UINT extra : {0x1000u, 0u}) {
        hd.Flags = static_cast<D3D12_HEAP_FLAGS>(D3D12_HEAP_FLAG_ALLOW_ONLY_NON_RT_DS_TEXTURES | extra);
        if (SUCCEEDED(device->CreateHeap(&hd, IID_PPV_ARGS(nb->heap.ReleaseAndGetAddressOf())))) return nb;
    }
    return nullptr;
}
Microsoft::WRL::ComPtr<TexBlock> take_hole(ID3D12Device* device, const UINT64 size, const UINT64 step, UINT64& at) {
    std::lock_guard<std::mutex> hlk(g_hole_mu);
    auto& v = holed();
    TexBlock* best = nullptr;
    std::size_t bi = 0;
    const auto now = std::chrono::steady_clock::now();
    for (TexBlock* b : v) {
        if (b->device != device || b->refs.load() == 0) continue;
        for (std::size_t i = 0; i < b->holes.size(); ++i) {
            const auto& h = b->holes[i];
            const UINT64 a = (h.at + step - 1) & ~(step - 1);
            if (a + size > h.at + h.size || now - h.since < std::chrono::seconds(3)) continue;
            if (!best || h.size < best->holes[bi].size) best = b, bi = i;
        }
    }
    if (!best) return nullptr;
    // (held before anything else: its last texture may be going right now - then it is not for us)
    ULONG r = best->refs.load();
    do {
        if (r == 0) return nullptr;
    } while (!best->refs.compare_exchange_weak(r, r + 1));
    Microsoft::WRL::ComPtr<TexBlock> out;
    out.Attach(best);
    const TexBlock::Hole h = best->holes[bi];
    best->holes[bi] = best->holes.back();
    best->holes.pop_back();
    at = (h.at + step - 1) & ~(step - 1);
    if (at > h.at) best->holes.push_back({h.at, at - h.at, h.since});
    if (at + size < h.at + h.size) best->holes.push_back({at + size, h.at + h.size - at - size, h.since});
    g_hole_bytes.fetch_sub(size);
    if (best->holes.empty()) v.erase(std::find(v.begin(), v.end(), best));
    return out;
}
void bury_dead_heaps();
// Making a block waits for Windows to find that much video memory - tens of ms, hundreds on a card that is full. A
// thread of its own does it ahead of time.
void start_block_maker() {
    static std::once_flag once;
    std::call_once(once, [] {
        std::thread([] {
            for (;;) {
                Microsoft::WRL::ComPtr<ID3D12Device> dev;
                {
                    std::unique_lock<std::mutex> lk(g_block_mu);
                    if (block_cv().wait_for(lk, std::chrono::seconds(2),
                                            [] { return blocks().device && blocks().spare.size() < spare_blocks(); }))
                        dev = blocks().device;
                }
                bury_dead_heaps();
                if (!dev) continue;
                auto b = make_block(dev.Get(), true);
                const bool made = b != nullptr;
                {
                    std::lock_guard<std::mutex> lk(g_block_mu);
                    if (made && blocks().device == dev) blocks().spare.push_back(std::move(b));
                }
                if (!made) std::this_thread::sleep_for(std::chrono::seconds(1)); // (no memory: not over and over)
            }
        }).detach();
    });
}
// (its last texture is only just being destroyed when a block goes: its memory is given back a little later)
struct DeadHeap {
    std::chrono::steady_clock::time_point at;
    Microsoft::WRL::ComPtr<ID3D12Heap> heap;
};
std::mutex g_dead_mu;
std::vector<DeadHeap> g_dead;
ULONG TexBlock::Release() {
    const ULONG n = --refs;
    if (n == 0) {
        {
            std::lock_guard<std::mutex> lk(g_hole_mu);
            auto& v = holed();
            if (const auto it = std::find(v.begin(), v.end(), this); it != v.end()) v.erase(it);
            for (const auto& h : holes) g_hole_bytes.fetch_sub(h.size);
        }
        {
            std::lock_guard<std::mutex> lk(g_dead_mu);
            g_dead.push_back({std::chrono::steady_clock::now(), std::move(heap)});
        }
        g_blocks_alive.fetch_sub(1);
        delete this;
    }
    return n;
}
void bury_dead_heaps() {
    const GpuSlow slow("texture blocks freed");
    std::vector<DeadHeap> go; // (freed after the lock)
    std::lock_guard<std::mutex> lk(g_dead_mu);
    const auto now = std::chrono::steady_clock::now();
    for (std::size_t i = 0; i < g_dead.size();) {
        if (now - g_dead[i].at > std::chrono::seconds(3)) {
            go.push_back(std::move(g_dead[i]));
            g_dead[i] = std::move(g_dead.back());
            g_dead.pop_back();
        } else {
            ++i;
        }
    }
}
bool env_off(const char* name) {
    const char* e = std::getenv(name);
    return e && *e == '0';
}
// (any thread) an empty texture waiting for its copy
Microsoft::WRL::ComPtr<ID3D12Resource> make_texture(ID3D12Device* device, D3D12_RESOURCE_DESC desc) {
    static const bool s_blocks = !env_off("FEDITOR_TEX_BLOCKS");
    Microsoft::WRL::ComPtr<ID3D12Resource> r;
    if (s_blocks) {
        // (a texture whose largest level is at most 64 KB may lie on 4 KB steps instead of 64 KB ones)
        static const bool s_small = !env_off("FEDITOR_TEX_SMALL");
        const bool bc1 = desc.Format == DXGI_FORMAT_BC1_UNORM || desc.Format == DXGI_FORMAT_BC4_UNORM;
        const UINT64 top = desc.Width * desc.Height * (desc.Format == DXGI_FORMAT_R8G8B8A8_UNORM ? 8u : bc1 ? 1u : 2u) / 2u;
        D3D12_RESOURCE_ALLOCATION_INFO ai{};
        if (s_small && top <= D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT) {
            desc.Alignment = D3D12_SMALL_RESOURCE_PLACEMENT_ALIGNMENT;
            ai = device->GetResourceAllocationInfo(0, 1, &desc);
            if (ai.Alignment != D3D12_SMALL_RESOURCE_PLACEMENT_ALIGNMENT || ai.SizeInBytes == 0 || ai.SizeInBytes > kTexBlockBytes)
                desc.Alignment = 0; // (the card wants 64 KB)
        }
        if (desc.Alignment == 0) ai = device->GetResourceAllocationInfo(0, 1, &desc);
        const UINT64 step = desc.Alignment != 0 ? desc.Alignment : static_cast<UINT64>(D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT);
        const auto place = [step](UINT64 used) { return (used + step - 1) & ~(step - 1); };
        if (ai.SizeInBytes > 0 && ai.SizeInBytes <= kTexBlockBytes && ai.Alignment <= D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT) {
            Microsoft::WRL::ComPtr<TexBlock> b;
            UINT64 at = 0;
            bool in_hole = false;
            {
                std::unique_lock<std::mutex> lk(g_block_mu);
                auto& st = blocks();
                if (st.device.Get() == device) {
                    static const bool s_holes = !env_off("FEDITOR_TEX_HOLES");
                    if (s_holes) b = take_hole(device, ai.SizeInBytes, step, at);
                    in_hole = b != nullptr;
                    if (!b)
                    for (auto& o : st.open)
                        if (place(o->used) + ai.SizeInBytes <= kTexBlockBytes) {
                            b = o;
                            break;
                        }
                    if (!b) {
                        if (!st.spare.empty()) {
                            b = std::move(st.spare.back());
                            st.spare.pop_back();
                            block_cv().notify_one();
                        } else {
                            lk.unlock();
                            b = make_block(device);
                            lk.lock();
                        }
                        if (b && st.device.Get() == device) {
                            // (the fullest one goes: no more is put in it, its textures keep it)
                            if (st.open.size() >= kOpenBlocks)
                                st.open.erase(std::max_element(st.open.begin(), st.open.end(),
                                                               [](const auto& x, const auto& y) { return x->used < y->used; }));
                            st.open.push_back(b);
                        }
                    }
                    if (b && !in_hole) {
                        at = place(b->used);
                        b->used = at + ai.SizeInBytes;
                    }
                }
            }
            if (b) {
                Microsoft::WRL::ComPtr<TexPlace> tp;
                tp.Attach(new TexPlace());
                tp->block = b;
                tp->at = at;
                tp->size = ai.SizeInBytes;
                if (SUCCEEDED(device->CreatePlacedResource(b->heap.Get(), at, &desc, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                                           IID_PPV_ARGS(r.GetAddressOf()))) &&
                    SUCCEEDED(r->SetPrivateDataInterface(kTexBlockGuid, tp.Get())))
                    return r;
            }
            r.Reset();
        }
    }
    desc.Alignment = 0;
    CD3DX12_HEAP_PROPERTIES default_heap(D3D12_HEAP_TYPE_DEFAULT);
    throw_hr(device->CreateCommittedResource(&default_heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COPY_DEST,
                                             nullptr, IID_PPV_ARGS(r.ReleaseAndGetAddressOf())),
             "texture resource");
    return r;
}
} // namespace
void set_texture_block_device(ID3D12Device* device) {
    BlockStore old; // (let go after the lock)
    {
        std::lock_guard<std::mutex> lk(g_block_mu);
        std::swap(old, blocks());
        blocks().device = omsi::gfx::gl::mirror::enabled() || env_off("FEDITOR_TEX_BLOCKS") ? nullptr : device;
    }
    if (device) {
        BOOL any_size = FALSE; // (D3D12_FEATURE_DATA_D3D12_OPTIONS8: UnalignedBlockTexturesSupported)
        constexpr auto kOptions8 = static_cast<D3D12_FEATURE>(36);
        g_uneven_bc.store(SUCCEEDED(device->CheckFeatureSupport(kOptions8, &any_size, sizeof any_size)) && any_size);
        start_block_maker();
    }
    block_cv().notify_one();
}

TextureMemory texture_memory() {
    static std::mutex mu;
    std::lock_guard<std::mutex> own(mu);
    TextureMemory m;
    static ID3D12Device* s_of = nullptr; // (compared only)
    static Microsoft::WRL::ComPtr<IDXGIAdapter3> s_adapter;
    Microsoft::WRL::ComPtr<ID3D12Device> dev;
    {
        std::lock_guard<std::mutex> lk(g_block_mu);
        dev = blocks().device;
        m.spare = blocks().spare.size();
    }
    m.blocks = g_blocks_alive.load();
    m.free_mb = g_hole_bytes.load() >> 20;
    if (!dev) return m;
    if (s_of != dev.Get()) {
        s_of = dev.Get();
        s_adapter.Reset();
        Microsoft::WRL::ComPtr<IDXGIFactory4> f;
        if (SUCCEEDED(CreateDXGIFactory2(0, IID_PPV_ARGS(f.GetAddressOf()))))
            (void)f->EnumAdapterByLuid(dev->GetAdapterLuid(), IID_PPV_ARGS(s_adapter.GetAddressOf()));
    }
    DXGI_QUERY_VIDEO_MEMORY_INFO vi{};
    if (s_adapter && SUCCEEDED(s_adapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &vi))) {
        m.used_mb = vi.CurrentUsage >> 20;
        m.budget_mb = vi.Budget >> 20;
    }
    return m;
}

namespace {
// 0: room enough. 1: over 85 % of what Windows grants. 2: over all of it. It goes back only 10 % lower.
int texture_pressure() {
    static const bool s_on = !env_off("FEDITOR_TEX_BUDGET");
    if (!s_on) return 0;
    static std::atomic<std::int64_t> s_next{0};
    const std::int64_t now = std::chrono::duration_cast<std::chrono::milliseconds>(
                                 std::chrono::steady_clock::now().time_since_epoch()).count();
    std::int64_t next = s_next.load();
    if (now < next || !s_next.compare_exchange_strong(next, now + 250)) return g_pressure.load();
    const TextureMemory m = texture_memory();
    if (m.budget_mb == 0) return g_pressure.load();
    const std::uint64_t pct = (m.used_mb - (std::min)(m.used_mb, m.free_mb)) * 100u / m.budget_mb;
    const int was = g_pressure.load();
    int p = pct >= 100u ? 2 : pct >= 85u ? 1 : 0;
    if (p < was) p = pct >= 90u ? 2 : pct >= 75u ? (std::min)(was, 1) : 0;
    if (p != was) {
        g_pressure.store(p);
        omsi::log::info("texture budget: level " + std::to_string(p) + " used_mb=" + std::to_string(m.used_mb) +
                        " budget_mb=" + std::to_string(m.budget_mb));
    }
    return p;
}
void say_new_owner(ID3D12GraphicsCommandList* cl, ID3D12Resource* r) {
    // (only one that lies in a block: on a texture too large for one - over 65 MB, a BeamNG ground of 4096 - the list
    //  could not be closed any more, and every picture in it came out white)
    UINT n = 0;
    if (!r || FAILED(r->GetPrivateData(kTexBlockGuid, &n, nullptr)) || n == 0) return;
    D3D12_RESOURCE_BARRIER b{};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_ALIASING;
    b.Aliasing.pResourceAfter = r;
    cl->ResourceBarrier(1, &b);
}
thread_local bool t_keep_largest = false;
std::mutex g_low_mu;
std::vector<ID3D12Resource*> g_low; // (put up without their largest level: far_textures.cpp fetches it on coming near)
void note_low(ID3D12Resource* r) {
    std::lock_guard<std::mutex> lk(g_low_mu);
    if (g_low.size() < 65536) g_low.push_back(r);
}
// Largest level left out of a texture going up now: 2048 and more on a nearly full card, 1024 too on an over-full one.
// (never one without levels - writing, photos -, nor where the next level is no whole number of blocks)
bool leave_top_out(std::uint32_t width, std::uint32_t height, std::uint32_t levels) {
    if (t_ignore_max_edge || t_keep_largest || t_tex_of == 2 || levels < 2u) return false;
    const std::uint32_t edge = (std::max)(width, height);
    if (edge < 1024u || (width / 2u) % 4u != 0 || (height / 2u) % 4u != 0 || width < 8u || height < 8u) return false;
    const int p = texture_pressure();
    return p > 0 && edge >= (p > 1 ? 1024u : 2048u);
}
} // namespace

void set_thread_keep_largest_level(const bool on) { t_keep_largest = on; }
int texture_shortage() {
    const TextureMemory m = texture_memory();
    if (m.budget_mb == 0) return 0;
    static const std::uint64_t s_test = [] { // (tests: as if Windows granted only so many MB)
        const char* e = std::getenv("FEDITOR_TEX_GRANT");
        return e ? static_cast<std::uint64_t>(std::strtoull(e, nullptr, 10)) : 0ull;
    }();
    const std::uint64_t pct = (m.used_mb - (std::min)(m.used_mb, m.free_mb)) * 100u / (s_test ? s_test : m.budget_mb);
    return pct >= 97u ? 2 : pct >= 78u ? 1 : 0;
}
Microsoft::WRL::ComPtr<ID3D12Resource> make_texture_in_block(ID3D12Device* device, const D3D12_RESOURCE_DESC& desc) {
    return make_texture(device, desc);
}
namespace texture_detail {
bool texture_room_ready() {
    constexpr UINT64 kWant = 22ull << 20; // (a packed 4096 x 4096 one with its mips)
    static std::atomic<std::int64_t> s_since{0};
    {
        std::lock_guard<std::mutex> lk(g_block_mu);
        auto& st = blocks();
        bool room = !st.device || !st.spare.empty();
        for (const auto& o : st.open) room = room || o->used + kWant <= kTexBlockBytes;
        if (room) {
            s_since.store(0);
            return true;
        }
    }
    block_cv().notify_one(); // (the maker thread is at it: 10-30 ms)
    const std::int64_t now = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
    if (s_since.load() == 0) s_since.store(now);
    return now - s_since.load() > 500; // (no block comes: made where it is needed, as ever)
}
} // namespace texture_detail
void texture_take_low(const std::function<void(ID3D12Resource*)>& fn) {
    std::vector<ID3D12Resource*> v;
    {
        std::lock_guard<std::mutex> lk(g_low_mu);
        v.swap(g_low);
    }
    for (auto* r : v) fn(r);
}

namespace texture_detail {


// CPU-only: builds the full RGBA mip chain (max-edge scale, leaf dilation, alpha-weighted box filter).
// Thread-safe (no D3D calls) so prefetch workers can run it ahead of the UI-thread GPU upload.
RgbaMipChain build_rgba_mip_chain(const std::uint8_t* pixels, std::uint32_t width, std::uint32_t height,
                                  std::uint32_t src_stride, std::uint32_t mip_levels) {
    RgbaMipChain chain{};
    if (!pixels || width == 0 || height == 0) return chain;

    if (src_stride == 0) src_stride = width * 4u;
    std::vector<std::uint8_t> level0(static_cast<std::size_t>(width) * height * 4u);
    const std::uint32_t packed_row = width * 4u;
    for (std::uint32_t y = 0; y < height; ++y)
        std::memcpy(level0.data() + y * packed_row, pixels + y * src_stride, packed_row);

    const std::uint32_t max_edge = t_ignore_max_edge ? 0u : texture_max_edge();
    if (max_edge > 0 && (width > max_edge || height > max_edge)) {
        const float scale = static_cast<float>(max_edge) / static_cast<float>((std::max)(width, height));
        const std::uint32_t nw = (std::max)(1u, static_cast<std::uint32_t>(width * scale + 0.5f));
        const std::uint32_t nh = (std::max)(1u, static_cast<std::uint32_t>(height * scale + 0.5f));
        std::vector<std::uint8_t> scaled(static_cast<std::size_t>(nw) * nh * 4u);
        auto sample = [&](float fx, float fy, int c) -> float {
            fx = (std::max)(0.f, (std::min)(fx, static_cast<float>(width - 1u)));
            fy = (std::max)(0.f, (std::min)(fy, static_cast<float>(height - 1u)));
            const std::uint32_t x0 = static_cast<std::uint32_t>(fx);
            const std::uint32_t y0 = static_cast<std::uint32_t>(fy);
            const std::uint32_t x1 = (std::min)(x0 + 1u, width - 1u);
            const std::uint32_t y1 = (std::min)(y0 + 1u, height - 1u);
            const float tx = fx - static_cast<float>(x0);
            const float ty = fy - static_cast<float>(y0);
            const float a = level0[(y0 * width + x0) * 4u + c];
            const float b = level0[(y0 * width + x1) * 4u + c];
            const float d = level0[(y1 * width + x0) * 4u + c];
            const float e = level0[(y1 * width + x1) * 4u + c];
            return a * (1.f - tx) * (1.f - ty) + b * tx * (1.f - ty) + d * (1.f - tx) * ty + e * tx * ty;
        };
        for (std::uint32_t y = 0; y < nh; ++y) {
            const float fy = (static_cast<float>(y) + 0.5f) * static_cast<float>(height) / static_cast<float>(nh) - 0.5f;
            for (std::uint32_t x = 0; x < nw; ++x) {
                const float fx =
                    (static_cast<float>(x) + 0.5f) * static_cast<float>(width) / static_cast<float>(nw) - 0.5f;
                for (int c = 0; c < 4; ++c)
                    scaled[(y * nw + x) * 4u + c] =
                        static_cast<std::uint8_t>((std::min)(255.f, sample(fx, fy, c) + 0.5f));
            }
        }
        level0 = std::move(scaled);
        width = nw;
        height = nh;
    }

    // Full CPU mip chain for aniso sampling (no GenerateMips in DX12 without RT).
    // mip_levels==0 → auto chain; 1 → text/UI (mips smear glyph alpha into a solid plane).
    UINT levels = mip_levels;
    if (levels == 0) {
        levels = 1;
        UINT w = width, h = height;
        while (w > 1 || h > 1) {
            w = (std::max)(1u, w / 2u);
            h = (std::max)(1u, h / 2u);
            ++levels;
            if (levels >= 16u) break; // full chain through 1×1 for up to 32k edges
        }
    } else {
        levels = (std::max)(1u, (std::min)(levels, 16u));
    }
    chain.width = width;
    chain.height = height;
    chain.levels = levels;
    chain.mips.resize(levels);
    std::vector<std::uint8_t> cur = std::move(level0);
    std::uint32_t cw = width, ch = height;
    for (UINT mip = 0; mip < levels; ++mip) {
        // (nothing is filtered from the last one. Spread and thrown away all the same, it was most of the time of a text
        //  going up, which has this one level only and is made on the main thread: signs, boards, the buses' displays)
        if (mip + 1 >= levels) {
            chain.mips[mip] = std::move(cur);
            break;
        }
        chain.mips[mip] = cur; // stored level is the undilated one; next level is filtered from the dilated one
        // Dilate leaf RGB into transparent texels so aniso/mips don't pull black/sky into cutout edges.
        {
            std::vector<std::uint8_t> dil = cur;
            for (std::uint32_t y = 0; y < ch; ++y) {
                for (std::uint32_t x = 0; x < cw; ++x) {
                    const std::size_t i = (static_cast<std::size_t>(y) * cw + x) * 4u;
                    if (cur[i + 3] >= 8) continue;
                    float wr = 0.f, wg = 0.f, wb = 0.f, wsum = 0.f;
                    for (int dy = -1; dy <= 1; ++dy) {
                        for (int dx = -1; dx <= 1; ++dx) {
                            if (dx == 0 && dy == 0) continue;
                            const int nx = static_cast<int>(x) + dx;
                            const int ny = static_cast<int>(y) + dy;
                            if (nx < 0 || ny < 0 || nx >= static_cast<int>(cw) || ny >= static_cast<int>(ch))
                                continue;
                            const std::size_t ni =
                                (static_cast<std::size_t>(ny) * cw + static_cast<std::size_t>(nx)) * 4u;
                            const float aw = static_cast<float>(cur[ni + 3]);
                            if (aw < 8.f) continue;
                            wr += static_cast<float>(cur[ni + 0]) * aw;
                            wg += static_cast<float>(cur[ni + 1]) * aw;
                            wb += static_cast<float>(cur[ni + 2]) * aw;
                            wsum += aw;
                        }
                    }
                    if (wsum > 0.f) {
                        dil[i + 0] = static_cast<std::uint8_t>(wr / wsum + 0.5f);
                        dil[i + 1] = static_cast<std::uint8_t>(wg / wsum + 0.5f);
                        dil[i + 2] = static_cast<std::uint8_t>(wb / wsum + 0.5f);
                    }
                }
            }
            cur.swap(dil);
        }
        const std::uint32_t nw = (std::max)(1u, cw / 2u);
        const std::uint32_t nh = (std::max)(1u, ch / 2u);
        std::vector<std::uint8_t> next(static_cast<std::size_t>(nw) * nh * 4u);
        auto lin = [](std::uint8_t c) {
            const float x = static_cast<float>(c) * (1.f / 255.f);
            return x * x;
        };
        auto srgb = [](float x) -> std::uint8_t {
            x = (std::max)(0.f, x);
            return static_cast<std::uint8_t>((std::min)(255.f, std::sqrt(x) * 255.f + 0.5f));
        };
        // Alpha-weighted box filter (Unity/CE docs): opaque RGB doesn't bleed into cutouts.
        for (std::uint32_t y = 0; y < nh; ++y) {
            for (std::uint32_t x = 0; x < nw; ++x) {
                const std::uint32_t x0 = (std::min)(x * 2u, cw - 1u);
                const std::uint32_t y0 = (std::min)(y * 2u, ch - 1u);
                const std::uint32_t x1 = (std::min)(x0 + 1u, cw - 1u);
                const std::uint32_t y1 = (std::min)(y0 + 1u, ch - 1u);
                const std::size_t i00 = (y0 * cw + x0) * 4u;
                const std::size_t i10 = (y0 * cw + x1) * 4u;
                const std::size_t i01 = (y1 * cw + x0) * 4u;
                const std::size_t i11 = (y1 * cw + x1) * 4u;
                const float a00 = static_cast<float>(cur[i00 + 3]);
                const float a10 = static_cast<float>(cur[i10 + 3]);
                const float a01 = static_cast<float>(cur[i01 + 3]);
                const float a11 = static_cast<float>(cur[i11 + 3]);
                const float asum = a00 + a10 + a01 + a11;
                const std::size_t di = (static_cast<std::size_t>(y) * nw + x) * 4u;
                if (asum > 0.5f) {
                    for (int c = 0; c < 3; ++c) {
                        const float weighted =
                            (lin(cur[i00 + c]) * a00 + lin(cur[i10 + c]) * a10 + lin(cur[i01 + c]) * a01 +
                             lin(cur[i11 + c]) * a11) /
                            asum;
                        next[di + c] = srgb(weighted);
                    }
                } else {
                    for (int c = 0; c < 3; ++c) {
                        next[di + c] =
                            srgb(0.25f * (lin(cur[i00 + c]) + lin(cur[i10 + c]) + lin(cur[i01 + c]) +
                                          lin(cur[i11 + c])));
                    }
                }
                next[di + 3] = static_cast<std::uint8_t>(asum * 0.25f + 0.5f);
            }
        }
        cur = std::move(next);
        cw = nw;
        ch = nh;
    }
    return chain;
}

namespace {
// OpenGL backend: the picture lives in GL (gl_mirror); the D3D12 side keeps a 4x4 single-mip placeholder of the
// same format so its descriptors, caches and lifetimes work unchanged without holding the pixels twice in RAM.
Dx12Texture gl_placeholder(ID3D12Device* device, const D3D12_CPU_DESCRIPTOR_HANDLE srv_cpu,
                           const D3D12_GPU_DESCRIPTOR_HANDLE srv_gpu, DXGI_FORMAT format, std::uint32_t width,
                           std::uint32_t height, const std::function<void(ID3D12Resource*)>& reg) {
    Dx12Texture out{};
    D3D12_RESOURCE_DESC tex_desc{};
    tex_desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    tex_desc.Width = 4;
    tex_desc.Height = 4;
    tex_desc.DepthOrArraySize = 1;
    tex_desc.MipLevels = 1;
    tex_desc.Format = format;
    tex_desc.SampleDesc.Count = 1;
    CD3DX12_HEAP_PROPERTIES default_heap(D3D12_HEAP_TYPE_DEFAULT);
    throw_hr(device->CreateCommittedResource(&default_heap, D3D12_HEAP_FLAG_NONE, &tex_desc,
                                              D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, nullptr,
                                              IID_PPV_ARGS(out.resource.GetAddressOf())),
             "gl placeholder texture");
    reg(out.resource.Get());
    D3D12_SHADER_RESOURCE_VIEW_DESC srv_desc{};
    srv_desc.Format = format;
    srv_desc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    srv_desc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    srv_desc.Texture2D.MipLevels = 1;
    omsi_gl_create_srv(device, out.resource.Get(), &srv_desc, srv_cpu);
    out.srv_gpu = srv_gpu;
    out.width = width;
    out.height = height;
    out.valid = true;
    return out;
}
} // namespace

Dx12Texture upload_rgba_texture(ID3D12Device* device, ID3D12GraphicsCommandList* cmd_list,
                                const D3D12_CPU_DESCRIPTOR_HANDLE srv_cpu,
                                const D3D12_GPU_DESCRIPTOR_HANDLE srv_gpu, const std::uint8_t* pixels,
                                std::uint32_t width, std::uint32_t height, std::uint32_t src_stride,
                                std::uint32_t mip_levels) {
    return upload_rgba_mip_chain(device, cmd_list, srv_cpu, srv_gpu,
                                 build_rgba_mip_chain(pixels, width, height, src_stride, mip_levels));
}

namespace {
DXGI_FORMAT chain_format(const RgbaMipChain& chain) { return chain.bc7 ? DXGI_FORMAT_BC7_UNORM : DXGI_FORMAT_R8G8B8A8_UNORM; }
// the texture and a staging buffer with every level in it
void make_rgba_resources(ID3D12Device* device, const RgbaMipChain& chain, const std::uint32_t first,
                                  Microsoft::WRL::ComPtr<ID3D12Resource>& texture,
                                  Microsoft::WRL::ComPtr<ID3D12Resource>& staging,
                                  std::vector<D3D12_PLACED_SUBRESOURCE_FOOTPRINT>& footprints) {
    const std::uint32_t width = (std::max)(1u, chain.width >> first);
    const std::uint32_t height = (std::max)(1u, chain.height >> first);
    const UINT levels = chain.levels - first;

    D3D12_RESOURCE_DESC tex_desc{};
    tex_desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    tex_desc.Width = width;
    tex_desc.Height = height;
    tex_desc.DepthOrArraySize = 1;
    tex_desc.MipLevels = static_cast<UINT16>(levels);
    tex_desc.Format = chain_format(chain);
    tex_desc.SampleDesc.Count = 1;
    tex_desc.Flags = D3D12_RESOURCE_FLAG_NONE;

    texture = make_texture(device, tex_desc);

    footprints.resize(levels);
    std::vector<UINT> num_rows(levels);
    std::vector<UINT64> row_sizes(levels);
    UINT64 total_bytes = 0;
    device->GetCopyableFootprints(&tex_desc, 0, levels, 0, footprints.data(), num_rows.data(),
                                  row_sizes.data(), &total_bytes);

    staging = pool_acquire_buffer(device, D3D12_HEAP_TYPE_UPLOAD, total_bytes, D3D12_RESOURCE_STATE_GENERIC_READ,
                                  D3D12_RESOURCE_STATE_GENERIC_READ, nullptr);
    void* mapped = nullptr;
    if (!staging || FAILED(staging->Map(0, nullptr, &mapped)) || !mapped) throw std::runtime_error("rgba texture upload");
    auto* dst_base = static_cast<std::uint8_t*>(mapped);
    for (UINT mip = 0; mip < levels; ++mip) {
        const std::uint32_t mw = (std::max)(1u, width >> mip);
        const std::uint32_t mh = (std::max)(1u, height >> mip);
        const auto& src = chain.mips[mip + first];
        auto* dst = dst_base + footprints[mip].Offset;
        const UINT row_pitch = footprints[mip].Footprint.RowPitch;
        const std::size_t row = chain.bc7 ? (mw + 3u) / 4u * 16u : mw * 4u;
        const std::uint32_t rows = chain.bc7 ? (mh + 3u) / 4u : mh;
        for (std::uint32_t y = 0; y < rows; ++y) std::memcpy(dst + y * row_pitch, src.data() + y * row, row);
    }
    staging->Unmap(0, nullptr);
}
} // namespace

void compress_mip_chain(RgbaMipChain& chain) {
    static const bool s_on = !env_off("FEDITOR_TEX_BC7");
    if (!s_on || chain.bc7 || chain.levels == 0 || chain.mips.size() < chain.levels) return;
    if (omsi::gfx::gl::mirror::enabled()) return; // (OpenGL takes the pixels)
    // (whole blocks only at the top level; up to 128 x 128 it takes the smallest 64 KB of video memory either way)
    // (a 2230 x 2114 photo went up as it was, four times as large, and there are dozens in a big map)
    if ((!g_uneven_bc.load() && (chain.width % 4u != 0 || chain.height % 4u != 0)) || chain.width * chain.height <= 128u * 128u) return;
    for (std::uint32_t mip = 0; mip < chain.levels; ++mip)
        chain.mips[mip] = encode_bc7(chain.mips[mip].data(), (std::max)(1u, chain.width >> mip), (std::max)(1u, chain.height >> mip));
    chain.bc7 = true;
}

namespace {
std::atomic<ID3D12Device*> g_stage_device{nullptr}; // (the card textures go up to, known from the first one)
std::atomic<std::uint64_t> g_staged_bytes{0};
constexpr std::uint64_t kStagedCap = 128ull << 20;

Dx12Texture upload_staged(ID3D12Device* device, ID3D12GraphicsCommandList* cmd_list, const D3D12_CPU_DESCRIPTOR_HANDLE srv_cpu,
                          const D3D12_GPU_DESCRIPTOR_HANDLE srv_gpu, const RgbaMipChain& chain) {
    Dx12Texture out{};
    auto& s = *chain.staged;
    if (!s.buf) return out;
    const UINT first = leave_top_out(chain.width, chain.height, chain.levels) ? 1u : 0u;
    D3D12_RESOURCE_DESC td{};
    td.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    td.Width = (std::max)(1u, chain.width >> first);
    td.Height = (std::max)(1u, chain.height >> first);
    td.DepthOrArraySize = 1;
    td.MipLevels = static_cast<UINT16>(chain.levels - first);
    td.Format = s.format;
    td.SampleDesc.Count = 1;
    out.resource = make_texture(device, td);
    if (!out.resource) return out;
    out.upload_staging = std::move(s.buf);
    if (first) note_low(out.resource.Get());
    say_new_owner(cmd_list, out.resource.Get());
    for (UINT mip = 0; mip < td.MipLevels; ++mip) {
        D3D12_TEXTURE_COPY_LOCATION to{}, from{};
        to.pResource = out.resource.Get();
        to.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        to.SubresourceIndex = mip;
        from.pResource = out.upload_staging.Get();
        from.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        from.PlacedFootprint = s.at[mip + first];
        cmd_list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
    }
    const D3D12_RESOURCE_BARRIER b =
        dx12_transition_barrier(out.resource.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    cmd_list->ResourceBarrier(1, &b);
    D3D12_SHADER_RESOURCE_VIEW_DESC sv{};
    sv.Format = s.format;
    sv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    sv.Shader4ComponentMapping =
        s.format == DXGI_FORMAT_BC4_UNORM // (one channel: grey, not red; see upload_bc_texture)
            ? D3D12_ENCODE_SHADER_4_COMPONENT_MAPPING(D3D12_SHADER_COMPONENT_MAPPING_FROM_MEMORY_COMPONENT_0,
                                                     D3D12_SHADER_COMPONENT_MAPPING_FROM_MEMORY_COMPONENT_0,
                                                     D3D12_SHADER_COMPONENT_MAPPING_FROM_MEMORY_COMPONENT_0,
                                                     D3D12_SHADER_COMPONENT_MAPPING_FORCE_VALUE_1)
            : D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    sv.Texture2D.MipLevels = td.MipLevels;
    omsi_gl_create_srv(device, out.resource.Get(), &sv, srv_cpu);
    out.srv_gpu = srv_gpu;
    out.width = static_cast<std::uint32_t>(td.Width);
    out.height = td.Height;
    out.valid = true;
    return out;
}
} // namespace

StagedTex::~StagedTex() {
    if (buf) pool_retire_buffer(std::move(buf)); // (never went up)
    if (bytes) g_staged_bytes.fetch_sub(bytes);
}

std::shared_ptr<StagedTex> stage_levels(const DXGI_FORMAT format, const std::uint32_t width, const std::uint32_t height, const std::uint32_t levels,
                                        const std::vector<const std::uint8_t*>& level_data) {
    static const bool s_on = !env_off("FEDITOR_TEX_STAGE");
    auto* device = g_stage_device.load();
    if (!s_on || !device || levels == 0 || level_data.size() < levels || omsi::gfx::gl::mirror::enabled()) return nullptr;
    D3D12_RESOURCE_DESC td{};
    td.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    td.Width = width;
    td.Height = height;
    td.DepthOrArraySize = 1;
    td.MipLevels = static_cast<UINT16>(levels);
    td.Format = format;
    td.SampleDesc.Count = 1;
    auto s = std::make_shared<StagedTex>();
    s->at.resize(levels);
    std::vector<UINT> rows(levels);
    std::vector<UINT64> row_bytes(levels);
    UINT64 total = 0;
    device->GetCopyableFootprints(&td, 0, levels, 0, s->at.data(), rows.data(), row_bytes.data(), &total);
    if (total == ~0ull || total < (512ull << 10) || total > kStagedCap / 4) return nullptr;
    while (g_staged_bytes.load() + total > kStagedCap)
        if (!drop_oldest_staged()) return nullptr;
    s->buf = pool_acquire_buffer(device, D3D12_HEAP_TYPE_UPLOAD, total, D3D12_RESOURCE_STATE_GENERIC_READ, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr);
    void* mapped = nullptr;
    if (!s->buf || FAILED(s->buf->Map(0, nullptr, &mapped)) || !mapped) return nullptr;
    s->bytes = total;
    g_staged_bytes.fetch_add(total);
    s->format = format;
    for (UINT mip = 0; mip < levels; ++mip) {
        auto* dst = static_cast<std::uint8_t*>(mapped) + s->at[mip].Offset;
        for (UINT y = 0; y < rows[mip]; ++y)
            std::memcpy(dst + static_cast<std::size_t>(y) * s->at[mip].Footprint.RowPitch, level_data[mip] + static_cast<std::size_t>(y) * row_bytes[mip],
                        static_cast<std::size_t>(row_bytes[mip]));
    }
    s->buf->Unmap(0, nullptr);
    return s;
}

void stage_mip_chain(RgbaMipChain& chain) {
    if (chain.staged || chain.levels == 0 || chain.mips.size() < chain.levels) return;
    std::vector<const std::uint8_t*> at;
    for (std::uint32_t i = 0; i < chain.levels; ++i) at.push_back(chain.mips[i].data());
    chain.staged = stage_levels(chain_format(chain), chain.width, chain.height, chain.levels, at);
    if (chain.staged) chain.mips = {};
}

// UI-thread part: the texture, its staging copy and the SRV of a prebuilt chain. No per-texel work here. (Making the
// resources on the prefetch workers as well was slower: the driver holds up the main thread for each of them.)
Dx12Texture upload_rgba_mip_chain(ID3D12Device* device, ID3D12GraphicsCommandList* cmd_list,
                                  const D3D12_CPU_DESCRIPTOR_HANDLE srv_cpu,
                                  const D3D12_GPU_DESCRIPTOR_HANDLE srv_gpu, const RgbaMipChain& chain) {
    Dx12Texture out{};
    if (!device || !cmd_list || chain.levels == 0 || chain.width == 0 || chain.height == 0) return out;
    if (g_stage_device.load() != device) {
        device->AddRef(); // (a worker may still be at it when the window closes)
        g_stage_device.store(device);
    }
    if (chain.staged) return upload_staged(device, cmd_list, srv_cpu, srv_gpu, chain);
    if (chain.mips.size() < chain.levels) return out;
    std::uint32_t width = chain.width;
    std::uint32_t height = chain.height;
    UINT levels = chain.levels;
    if (omsi::gfx::gl::mirror::enabled())
        return gl_placeholder(device, srv_cpu, srv_gpu, DXGI_FORMAT_R8G8B8A8_UNORM, width, height,
                              [&](ID3D12Resource* r) { omsi::gfx::gl::mirror::register_rgba(r, width, height, chain.mips, levels); });
    const std::uint32_t first = leave_top_out(width, height, levels) ? 1u : 0u;
    width = (std::max)(1u, width >> first);
    height = (std::max)(1u, height >> first);
    levels -= first;
    std::vector<D3D12_PLACED_SUBRESOURCE_FOOTPRINT> footprints;
    make_rgba_resources(device, chain, first, out.resource, out.upload_staging, footprints);
    if (first) note_low(out.resource.Get());

    say_new_owner(cmd_list, out.resource.Get());
    for (UINT mip = 0; mip < levels; ++mip) {
        D3D12_TEXTURE_COPY_LOCATION dst_loc{};
        dst_loc.pResource = out.resource.Get();
        dst_loc.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        dst_loc.SubresourceIndex = mip;

        D3D12_TEXTURE_COPY_LOCATION src_loc{};
        src_loc.pResource = out.upload_staging.Get();
        src_loc.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        src_loc.PlacedFootprint = footprints[mip];
        cmd_list->CopyTextureRegion(&dst_loc, 0, 0, 0, &src_loc, nullptr);
    }

    D3D12_RESOURCE_BARRIER barrier = dx12_transition_barrier(out.resource.Get(), D3D12_RESOURCE_STATE_COPY_DEST,
                                                             D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    cmd_list->ResourceBarrier(1, &barrier);

    D3D12_SHADER_RESOURCE_VIEW_DESC srv_desc{};
    srv_desc.Format = chain_format(chain);
    srv_desc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    srv_desc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    srv_desc.Texture2D.MipLevels = levels;
    omsi_gl_create_srv(device, out.resource.Get(), &srv_desc, srv_cpu);

    out.srv_gpu = srv_gpu;
    out.width = width;
    out.height = height;
    out.valid = true;
    return out;
}

Dx12Texture upload_bc_texture(ID3D12Device* device, ID3D12GraphicsCommandList* cmd_list,
                              const D3D12_CPU_DESCRIPTOR_HANDLE srv_cpu,
                              const D3D12_GPU_DESCRIPTOR_HANDLE srv_gpu, DXGI_FORMAT format,
                              const std::uint8_t* blocks, std::uint32_t width, std::uint32_t height,
                              std::uint32_t mip_levels) {
    Dx12Texture out{};
    if (!device || !cmd_list || !blocks || width == 0 || height == 0) return out;
    if (!is_block_compressed(format)) return out;
    UINT levels = (std::max)(1u, (std::min)(mip_levels, 16u));
    if (omsi::gfx::gl::mirror::enabled())
        return gl_placeholder(device, srv_cpu, srv_gpu, format, width, height, [&](ID3D12Resource* r) {
            omsi::gfx::gl::mirror::register_bc(r, static_cast<std::uint32_t>(format), width, height, blocks, levels,
                                               bc_block_bytes(format));
        });
    const bool top_out = leave_top_out(width, height, levels);
    if (top_out) {
        blocks += static_cast<std::size_t>((width + 3u) / 4u) * ((height + 3u) / 4u) * bc_block_bytes(format);
        width /= 2u;
        height /= 2u;
        --levels;
    }

    D3D12_RESOURCE_DESC tex_desc{};
    tex_desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    tex_desc.Width = width;
    tex_desc.Height = height;
    tex_desc.DepthOrArraySize = 1;
    tex_desc.MipLevels = static_cast<UINT16>(levels);
    tex_desc.Format = format;
    tex_desc.SampleDesc.Count = 1;
    tex_desc.Flags = D3D12_RESOURCE_FLAG_NONE;

    out.resource = make_texture(device, tex_desc);
    if (top_out) note_low(out.resource.Get());

    std::vector<D3D12_PLACED_SUBRESOURCE_FOOTPRINT> footprints(levels);
    std::vector<UINT> num_rows(levels);
    std::vector<UINT64> row_sizes(levels);
    UINT64 total_bytes = 0;
    device->GetCopyableFootprints(&tex_desc, 0, levels, 0, footprints.data(), num_rows.data(),
                                  row_sizes.data(), &total_bytes);

    out.upload_staging = pool_acquire_buffer(device, D3D12_HEAP_TYPE_UPLOAD, total_bytes, D3D12_RESOURCE_STATE_GENERIC_READ,
                                             D3D12_RESOURCE_STATE_GENERIC_READ, nullptr);
    if (!out.upload_staging) throw std::runtime_error("bc texture upload");

    const std::uint32_t block_bytes = bc_block_bytes(format);
    void* mapped = nullptr;
    out.upload_staging->Map(0, nullptr, &mapped);
    auto* dst_base = static_cast<std::uint8_t*>(mapped);
    const std::uint8_t* src = blocks;
    std::uint32_t cw = width, ch = height;
    for (UINT mip = 0; mip < levels; ++mip) {
        const std::uint32_t src_row = ((cw + 3u) / 4u) * block_bytes;
        auto* dst = dst_base + footprints[mip].Offset;
        for (UINT y = 0; y < num_rows[mip]; ++y)
            std::memcpy(dst + y * footprints[mip].Footprint.RowPitch,
                        src + static_cast<std::size_t>(y) * src_row, src_row);
        src += static_cast<std::size_t>(num_rows[mip]) * src_row;
        cw = (std::max)(1u, cw / 2u);
        ch = (std::max)(1u, ch / 2u);
    }
    out.upload_staging->Unmap(0, nullptr);

    say_new_owner(cmd_list, out.resource.Get());
    for (UINT mip = 0; mip < levels; ++mip) {
        D3D12_TEXTURE_COPY_LOCATION dst_loc{};
        dst_loc.pResource = out.resource.Get();
        dst_loc.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        dst_loc.SubresourceIndex = mip;
        D3D12_TEXTURE_COPY_LOCATION src_loc{};
        src_loc.pResource = out.upload_staging.Get();
        src_loc.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        src_loc.PlacedFootprint = footprints[mip];
        cmd_list->CopyTextureRegion(&dst_loc, 0, 0, 0, &src_loc, nullptr);
    }

    D3D12_RESOURCE_BARRIER barrier = dx12_transition_barrier(out.resource.Get(), D3D12_RESOURCE_STATE_COPY_DEST,
                                                             D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    cmd_list->ResourceBarrier(1, &barrier);

    D3D12_SHADER_RESOURCE_VIEW_DESC srv_desc{};
    srv_desc.Format = format;
    srv_desc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    // BC4 is single channel: replicate R into RGB and force alpha 1 so detail maps,
    // masks and AO read as greyscale instead of solid red.
    srv_desc.Shader4ComponentMapping =
        format == DXGI_FORMAT_BC4_UNORM
            ? D3D12_ENCODE_SHADER_4_COMPONENT_MAPPING(D3D12_SHADER_COMPONENT_MAPPING_FROM_MEMORY_COMPONENT_0,
                                                     D3D12_SHADER_COMPONENT_MAPPING_FROM_MEMORY_COMPONENT_0,
                                                     D3D12_SHADER_COMPONENT_MAPPING_FROM_MEMORY_COMPONENT_0,
                                                     D3D12_SHADER_COMPONENT_MAPPING_FORCE_VALUE_1)
            : D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    srv_desc.Texture2D.MipLevels = levels;
    omsi_gl_create_srv(device, out.resource.Get(), &srv_desc, srv_cpu);

    out.srv_gpu = srv_gpu;
    out.width = width;
    out.height = height;
    out.valid = true;
    return out;
}
} // namespace texture_detail

} // namespace omsi::gfx::dx12
