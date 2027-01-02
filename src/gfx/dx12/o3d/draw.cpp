#include "omsi/perf_profile.hpp"
#include <atomic>
#include <cctype>
#include "gfx/dx12/hello_o3d_renderer.hpp"

#include "gfx/dx12/common/dx12_common.hpp"
#include "gfx/dx12/o3d/internal.hpp"
#include "gfx/gfx_backend.hpp"
#include "ui/imgui_overlay.hpp"
#include "ui/ultralight_overlay.hpp"
#include "gfx/dx12/dx12_helpers.hpp"
#include "gfx/dx12/dx12_texture.hpp"
#include "gfx/dx12/gpu_slow.hpp"
#include "omsi/frustum.hpp"
#include "omsi/job_system.hpp"
#include <thread>
#include "omsi/logger.hpp"
#include "omsi/model_cfg.hpp"
#include "omsi/visible_runtime.hpp"
#include "omsi/o3d_format.hpp"
#include "omsi/visual_quality.hpp"
#include "o3d/o3d_loader.hpp"

#include <DirectXMath.h>

#include <d3d12.h>
#include <d3dcompiler.h>
#include <dxgi1_6.h>
#include <objbase.h>
#include <wrl/client.h>

#include <condition_variable>
#include <mutex>
#include <fstream>
#include <cstring>
#include <cstdlib>
#include <algorithm>
#include <cmath>
#include <chrono>
#include <array>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <sstream>
#include <iomanip>
#include <stdexcept>
#include <unordered_map>
#include <vector>
#include <unordered_set>

#pragma comment(lib, "d3d12.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "d3dcompiler.lib")
#pragma comment(lib, "ole32.lib")

namespace omsi::gfx::dx12 {
namespace {
// Final Release() of retired GPU buffers on a low-priority worker: destroying a resource goes down to the kernel
// and the driver (D3DKMTDestroyAllocation) and, done on the render thread, was the largest part of the slow frames
// while tiles stream in and out. D3D12 objects are free-threaded; the GPU is long done with these (8+ frames).
struct ReleaseQ {
    std::mutex mu;
    std::condition_variable cv;
    std::vector<Microsoft::WRL::ComPtr<ID3D12Resource>> items;
};
ReleaseQ* release_q() {
    static ReleaseQ* q = [] {
        auto* nq = new ReleaseQ();
        std::thread([nq] {
            SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
            std::vector<Microsoft::WRL::ComPtr<ID3D12Resource>> batch;
            for (;;) {
                {
                    std::unique_lock<std::mutex> lk(nq->mu);
                    nq->cv.wait(lk, [&] { return !nq->items.empty(); });
                    batch.swap(nq->items);
                }
                const GpuSlow slow("buffers freed", static_cast<std::uint64_t>(batch.size()) << 20); // (mb: how many)
                batch.clear();
            }
        }).detach();
        return nq;
    }();
    return q;
}
// {6F1C2A4E-8B3D-4E59-9A71-2C5D0E7B3F18}: marks a pooled buffer (its heap, size class and retire state)
const GUID kPoolTag = {0x6f1c2a4e, 0x8b3d, 0x4e59, {0x9a, 0x71, 0x2c, 0x5d, 0x0e, 0x7b, 0x3f, 0x18}};
struct PoolTag {
    std::uint32_t heap = 0;
    std::uint32_t state = 0;
    UINT64 cls = 0;
};
struct PoolEntry {
    Microsoft::WRL::ComPtr<ID3D12Resource> res;
    D3D12_RESOURCE_STATES state{};
};
struct BufferPool {
    std::mutex mu;
    std::unordered_map<UINT64, std::vector<PoolEntry>> free; // key: class bytes | heap in the low bits
    UINT64 free_bytes = 0;
    std::uint64_t hits = 0, misses = 0;
};
BufferPool& buffer_pool() {
    static BufferPool* p = new BufferPool();
    return *p;
}
constexpr UINT64 kPoolMaxFreeBytes = 384ull << 20;
UINT64 pool_class(UINT64 size) {
    UINT64 c = 64ull << 10;
    while (c < size) c <<= 1;
    return c;
}
Microsoft::WRL::ComPtr<ID3D12Resource> pool_make(ID3D12Device* device, D3D12_HEAP_TYPE heap, UINT64 cls, D3D12_RESOURCE_STATES state,
                                                 const char* what) {
    Microsoft::WRL::ComPtr<ID3D12Resource> r;
    const GpuSlow slow(what, cls);
    const CD3DX12_HEAP_PROPERTIES hp(heap);
    const CD3DX12_RESOURCE_DESC desc = CD3DX12_RESOURCE_DESC::Buffer(cls);
    // (0x1000 = CREATE_NOT_ZEROED: a pooled buffer is written before it is read, and comes back from the pool unwiped anyway)
    if (SUCCEEDED(device->CreateCommittedResource(&hp, static_cast<D3D12_HEAP_FLAGS>(0x1000), &desc, state, nullptr,
                                                  IID_PPV_ARGS(r.ReleaseAndGetAddressOf()))))
        return r;
    if (FAILED(device->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr,
                                               IID_PPV_ARGS(r.ReleaseAndGetAddressOf()))))
        return nullptr;
    return r;
}
// A size about to run out is filled up on a thread of its own: whoever asked for the one after the last made it himself,
// 10 to 30 ms in the middle of a frame.
struct RefillAsk {
    Microsoft::WRL::ComPtr<ID3D12Device> device;
    D3D12_HEAP_TYPE heap{};
    UINT64 cls = 0, key = 0;
    D3D12_RESOURCE_STATES state{};
    int n = 0;
};
struct RefillQ {
    std::mutex mu;
    std::condition_variable cv;
    std::vector<RefillAsk> asks;
    std::unordered_set<UINT64> open; // (keys asked for and not done yet)
};
RefillQ& refill_q() {
    static RefillQ* q = [] {
        auto* nq = new RefillQ();
        std::thread([nq] {
            SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
            for (;;) {
                RefillAsk a;
                {
                    std::unique_lock<std::mutex> lk(nq->mu);
                    nq->cv.wait(lk, [&] { return !nq->asks.empty(); });
                    a = std::move(nq->asks.back());
                    nq->asks.pop_back();
                }
                for (int i = 0; i < a.n; ++i) {
                    // (one at a time: a run of them held up the thread that records the picture)
                    std::this_thread::sleep_for(std::chrono::milliseconds(4));
                    { // (a full pool: not one made only to be thrown away, at every buffer asked for)
                        auto& p = buffer_pool();
                        std::lock_guard<std::mutex> lk(p.mu);
                        if (p.free_bytes + a.cls > kPoolMaxFreeBytes) break;
                    }
                    auto r = pool_make(a.device.Get(), a.heap, a.cls, a.state, "staging buffer ahead");
                    if (!r) break;
                    auto& p = buffer_pool();
                    std::lock_guard<std::mutex> lk(p.mu);
                    if (p.free_bytes + a.cls > kPoolMaxFreeBytes) break;
                    p.free[a.key].push_back({std::move(r), a.state});
                    p.free_bytes += a.cls;
                }
                std::lock_guard<std::mutex> lk(nq->mu);
                nq->open.erase(a.key);
            }
        }).detach();
        return nq;
    }();
    return *q;
}
void pool_refill(ID3D12Device* device, D3D12_HEAP_TYPE heap, UINT64 cls, UINT64 key, D3D12_RESOURCE_STATES state) {
    if (cls > (16ull << 20)) return; // (rare, and dear to keep)
    auto& q = refill_q();
    {
        std::lock_guard<std::mutex> lk(q.mu);
        if (!q.open.insert(key).second) return;
        q.asks.push_back({device, heap, cls, key, state, cls <= (1ull << 20) ? 6 : cls <= (4ull << 20) ? 3 : 1});
    }
    q.cv.notify_one();
}
} // namespace

void gpu_release_later(Microsoft::WRL::ComPtr<ID3D12Resource>&& r) {
    if (!r) return;
    auto* q = release_q();
    {
        std::lock_guard<std::mutex> lk(q->mu);
        q->items.push_back(std::move(r));
    }
    q->cv.notify_one();
}

Microsoft::WRL::ComPtr<ID3D12Resource> pool_acquire_buffer(ID3D12Device* device, D3D12_HEAP_TYPE heap, UINT64 size,
                                                          D3D12_RESOURCE_STATES create_state,
                                                          D3D12_RESOURCE_STATES final_state,
                                                          D3D12_RESOURCE_STATES* cur_state) {
    const UINT64 cls = pool_class(size);
    auto& p = buffer_pool();
    // (the final state is part of the key: a buffer only goes back to a user of the same kind - a VB/IB-state
    //  buffer handed to the copy queue made its list invalid)
    const UINT64 key = cls | static_cast<UINT64>(heap) | (static_cast<UINT64>(final_state) << 40);
    {
        PoolEntry e;
        std::size_t left = 0;
        {
            std::lock_guard<std::mutex> lk(p.mu);
            auto it = p.free.find(key);
            if (it != p.free.end() && !it->second.empty()) {
                e = std::move(it->second.back());
                it->second.pop_back();
                left = it->second.size();
                p.free_bytes -= cls;
                ++p.hits;
            } else {
                ++p.misses;
            }
        }
        if (left < 2) pool_refill(device, heap, cls, key, create_state);
        if (e.res) {
            PoolTag tag{static_cast<std::uint32_t>(heap), static_cast<std::uint32_t>(final_state), cls};
            e.res->SetPrivateData(kPoolTag, sizeof(tag), &tag);
            if (cur_state) *cur_state = e.state;
            return std::move(e.res);
        }
    }
    auto r = pool_make(device, heap, cls, create_state, "staging buffer");
    if (!r) return nullptr;
    PoolTag tag{static_cast<std::uint32_t>(heap), static_cast<std::uint32_t>(final_state), cls};
    r->SetPrivateData(kPoolTag, sizeof(tag), &tag);
    if (cur_state) *cur_state = create_state;
    return r;
}

void pool_warm(ID3D12Device* device) {
    static std::atomic<bool> s_done{false};
    if (!device || s_done.exchange(true)) return;
    try {
        std::thread([dev = Microsoft::WRL::ComPtr<ID3D12Device>(device)] {
            SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
            // (making one while a picture is drawn took 15-60 ms: this many at once is what a drive needs)
            struct Few {
                UINT64 size;
                int n;
            };
            for (const Few f : {Few{64ull << 10, 24}, Few{128ull << 10, 24}, Few{256ull << 10, 16}, Few{512ull << 10, 12},
                                Few{1ull << 20, 12}, Few{2ull << 20, 16}, Few{4ull << 20, 6}, Few{8ull << 20, 5}, Few{16ull << 20, 2},
                                Few{32ull << 20, 2}}) {
                const UINT64 key = f.size | static_cast<UINT64>(D3D12_HEAP_TYPE_UPLOAD) | (static_cast<UINT64>(D3D12_RESOURCE_STATE_GENERIC_READ) << 40);
                for (int i = 0; i < f.n; ++i) {
                    auto r = pool_make(dev.Get(), D3D12_HEAP_TYPE_UPLOAD, f.size, D3D12_RESOURCE_STATE_GENERIC_READ, "staging buffer ahead");
                    if (!r) break;
                    auto& p = buffer_pool();
                    std::lock_guard<std::mutex> lk(p.mu);
                    p.free[key].push_back({std::move(r), D3D12_RESOURCE_STATE_GENERIC_READ});
                    p.free_bytes += f.size;
                }
            }
        }).detach();
    } catch (...) {
    }
}

void pool_retire_buffer(Microsoft::WRL::ComPtr<ID3D12Resource>&& r) {
    if (!r) return;
    PoolTag tag{};
    UINT sz = sizeof(tag);
    if (FAILED(r->GetPrivateData(kPoolTag, &sz, &tag)) || sz != sizeof(tag)) {
        gpu_release_later(std::move(r));
        return;
    }
    // (shared - a clone's mesh, a chunk still drawing it: not ours to hand out again)
    r->AddRef();
    if (r->Release() > 1) {
        r.Reset();
        return;
    }
    auto& p = buffer_pool();
    {
        std::lock_guard<std::mutex> lk(p.mu);
        if (p.free_bytes + tag.cls <= kPoolMaxFreeBytes) {
            p.free[tag.cls | tag.heap | (static_cast<UINT64>(tag.state) << 40)].push_back({std::move(r), static_cast<D3D12_RESOURCE_STATES>(tag.state)});
            p.free_bytes += tag.cls;
            return;
        }
    }
    gpu_release_later(std::move(r));
}

namespace {
} // namespace
namespace {
// the editor-opacity ("fade") pass the recording thread is drawing the see-through chunks in: 0 none (the old
// single blended pass), 1 their depth prepass, 2 their colour where that depth is (see the ghost list below)
thread_local int t_fade_pass = 0;
thread_local bool t_z_prepass = false; // recording the depth prepass (see z_prepass_pso)
thread_local int t_mirror_pass = 0; // recording a bus mirror's picture (its own mirror meshes are left out)

// [PERF] Threads of the render's own for its parallel parts (frustum cull, opaque-pass recording). On the
// shared job pool they found every worker busy - streaming decode, or blocked on the disk's IO slots - and
// the caller ran every part itself (the parallel recording measured exactly as fast as the serial one).
// Above-normal priority: a frame's parts run ahead of background loading.
class RenderPool {
public:
    static constexpr int kHelpers = 3; // (the most helpers; the parts the callers cut their work in: kHelpers + 1)
    static RenderPool& get() {
        static RenderPool pool;
        return pool;
    }
    // helpers really running: one less than the CPU's logical cores, at most kHelpers (0 on a one-core PC)
    [[nodiscard]] int helpers() const { return helpers_; }
    // fn(part) for every part in [0, parts), each on whichever thread is free: helpers and caller take the next part
    // until none is left. A helper that wakes up late (every core busy) costs nothing: the caller has done its parts
    // meanwhile, and only waits for those already begun. Returns when all are done.
    void run(int parts, const std::function<void(int)>& fn) {
        if (parts <= 0) return;
        if (parts == 1 || helpers_ <= 0) {
            for (int p = 0; p < parts; ++p) call(fn, p);
            return;
        }
        std::unique_lock<std::mutex> lk(mu_);
        job_ = &fn;
        parts_ = parts;
        next_ = 0;
        gen_.fetch_add(1, std::memory_order_release); // (those looking on take it at once)
        const int wake = (std::min)(parts - 1, helpers_) - (helpers_ - asleep_);
        lk.unlock();
        for (int i = wake; i > 0; --i) cv_.notify_one();
        lk.lock();
        while (next_ < parts_) {
            const int p = next_++;
            lk.unlock();
            call(fn, p);
            lk.lock();
        }
        if (spin_ && running_ != 0) { // (the last part is nearly always done in less than going to sleep takes)
            lk.unlock();
            look_on([&] { return running_.load(std::memory_order_acquire) == 0; });
            lk.lock();
        }
        done_cv_.wait(lk, [&] { return running_ == 0; });
        job_ = nullptr;
        parts_ = next_ = 0;
    }
    ~RenderPool() {
        {
            std::lock_guard<std::mutex> lk(mu_);
            stop_ = true;
        }
        cv_.notify_all();
        for (auto& t : threads_)
            if (t.joinable()) t.detach(); // (process exit: never wait on them)
    }

private:
    RenderPool() {
        // One helper per logical core beyond the frame's own thread (at most kHelpers). On a one- or two-core PC three
        // helpers above normal priority only fought the frame thread for the CPU - the parts ran one after another
        // anyway, plus the switches. OMSI_RENDER_HELPERS=n sets it (0 = all on the frame thread).
        unsigned logical = std::thread::hardware_concurrency();
#ifdef _WIN32
        DWORD_PTR pm = 0, sm = 0;
        if (GetProcessAffinityMask(GetCurrentProcess(), &pm, &sm) && pm) {
            unsigned bits = 0;
            for (DWORD_PTR b = pm; b; b >>= 1) bits += static_cast<unsigned>(b & 1);
            if (bits > 0) logical = bits;
        }
#endif
        if (logical == 0) logical = 1;
        helpers_ = (std::clamp)(static_cast<int>(logical) - 1, 0, kHelpers);

        if (const char* e = std::getenv("OMSI_RENDER_HELPERS"); e && *e) helpers_ = (std::clamp)(std::atoi(e), 0, kHelpers);
        // (only with cores to spare: looking on keeps one from everybody else)
        // (off: four Porto drives with and without came out the same. FEDITOR_POOL_SPIN=1 turns it on)
        spin_ = logical >= 6 && std::getenv("FEDITOR_POOL_SPIN") != nullptr;
        omsi::log::info("render pool: " + std::to_string(helpers_) + " helper threads (" + std::to_string(logical) +
                        " logical CPUs)");
        for (int i = 0; i < helpers_; ++i) threads_.emplace_back([this] { loop(); });
    }
    // A frame hands out about ten jobs a tenth of a millisecond apart, and a sleeping thread needs as long to wake up:
    // whoever ran out of work looks on for a moment before it sleeps.
    template <class F>
    static void look_on(const F& ready) {
        const auto t0 = std::chrono::steady_clock::now();
        for (;;) {
            for (int k = 0; k < 24; ++k) {
                if (ready()) return;
                _mm_pause();
            }
            if (std::chrono::steady_clock::now() - t0 > std::chrono::microseconds(150)) return;
        }
    }
    static void call(const std::function<void(int)>& fn, int part) {
        try {
            fn(part);
        } catch (...) {
        }
    }
    void loop() {
#ifdef _WIN32
        // (above normal only with cores to spare: on two cores the one helper stays at normal next to the frame)
        SetThreadPriority(GetCurrentThread(), helpers_ >= 2 ? THREAD_PRIORITY_ABOVE_NORMAL : THREAD_PRIORITY_NORMAL);
#endif
        std::unique_lock<std::mutex> lk(mu_);
        bool worked = false;
        for (;;) {
            if (spin_ && worked && !stop_ && next_ >= parts_) {
                const std::uint32_t seen = gen_.load(std::memory_order_relaxed);
                lk.unlock();
                look_on([&] { return gen_.load(std::memory_order_acquire) != seen; });
                lk.lock();
            }
            worked = false;
            ++asleep_;
            cv_.wait(lk, [&] { return stop_ || next_ < parts_; });
            --asleep_;
            if (stop_) return;
            worked = true;
            // (claimed and counted under the lock: the caller cannot leave run() while a part of it goes on)
            const int p = next_++;
            const auto* job = job_;
            ++running_;
            lk.unlock();
            call(*job, p);
            lk.lock();
            if (--running_ == 0 && next_ >= parts_) done_cv_.notify_all();
        }
    }
    std::mutex mu_;
    std::condition_variable cv_, done_cv_;
    const std::function<void(int)>* job_ = nullptr;
    int parts_ = 0, next_ = 0, asleep_ = 0; // (under mu_, as stop_)
    std::atomic<int> running_{0};           // (changed under mu_)
    std::atomic<std::uint32_t> gen_{0};
    bool spin_ = false;
    bool stop_ = false;
    int helpers_ = 0;
    std::vector<std::thread> threads_;
};

// [PERF] The shadow cascades' recording on a thread of its own (it overlaps the whole picture recording):
// queued on the job pool behind loading jobs it often had not started when the main thread was done
// (POPULATE_SLOW csm_wait 4-13 ms) and the main thread ran it itself.
class ShadowThread {
public:
    static ShadowThread& get() {
        static ShadowThread t{0};
        return t;
    }
    explicit ShadowThread(int) : thread_([this] { loop(); }) {} // (one more thread of the kind: RecordThread)
    void submit(std::function<void()> job) {
        {
            std::lock_guard<std::mutex> lk(mu_);
            job_ = std::move(job);
        }
        cv_.notify_one();
    }
    ~ShadowThread() {
        {
            std::lock_guard<std::mutex> lk(mu_);
            stop_ = true;
        }
        cv_.notify_one();
        if (thread_.joinable()) thread_.detach();
    }

private:
    void loop() {
#ifdef _WIN32
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
#endif
        for (;;) {
            std::function<void()> job;
            {
                std::unique_lock<std::mutex> lk(mu_);
                cv_.wait(lk, [&] { return stop_ || static_cast<bool>(job_); });
                if (stop_) return;
                job = std::move(job_);
                job_ = nullptr;
            }
            try {
                job();
            } catch (...) {
            }
        }
    }
    std::mutex mu_;
    std::condition_variable cv_;
    std::function<void()> job_;
    bool stop_ = false;
    std::thread thread_;
};

// [PERF] The same for the ground and the opaque pass of the picture, while the frame's own thread records what comes after.
class RecordThread {
public:
    static ShadowThread& get() {
        static ShadowThread t{0};
        return t;
    }
};

// The matrix a chunk is drawn with (transposed, as the shaders read it), the same in every pass of a view: the depth
// prepass, the colour and the instances must agree to the last bit. In the window's own view (set_view_exact) the eye is
// taken off the chunk's place before anything is multiplied. The order of the brackets matters: two near floats subtract
// without error, their sum with a small part first would not (no /fp:fast for this file).
XMFLOAT4X4 chunk_wvp(const HelloO3dRenderer::Impl& d, const GpuMeshChunk& c, const XMFLOAT4X4* own = nullptr) { // own: in place of its matrix, in the same place
    XMFLOAT4X4 out;
    if (!d.has_view_proj_ || c.screen_space) {
        DirectX::XMStoreFloat4x4(&out, DirectX::XMMatrixIdentity());
        return out;
    }
    XMFLOAT4X4 w = own ? *own : c.local_world_transposed;
    if (d.view_exact) {
        // (the low part is for the place it was said for)
        const bool has_lo = w._14 == c.world_lo_at[0] && w._24 == c.world_lo_at[1] && w._34 == c.world_lo_at[2];
        const float lo[3] = {has_lo ? c.world_lo[0] : 0.f, has_lo ? c.world_lo[1] : 0.f, has_lo ? c.world_lo[2] : 0.f};
        w._14 = (w._14 - d.eye_hi[0]) + (lo[0] - d.eye_lo[0]);
        w._24 = (w._24 - d.eye_hi[1]) + (lo[1] - d.eye_lo[1]);
        w._34 = (w._34 - d.eye_hi[2]) + (lo[2] - d.eye_lo[2]);
    }
    const DirectX::XMMATRIX vp_t = DirectX::XMLoadFloat4x4(d.view_exact ? &d.view_rot_proj_transposed_ : &d.view_proj_transposed_);
    DirectX::XMStoreFloat4x4(&out, DirectX::XMMatrixMultiply(vp_t, DirectX::XMLoadFloat4x4(&w))); // transpose(W * VP) = VP^T * W^T
    return out;
}

// OMSI_VEG_CUTOUT=1: render alpha-blend textured foliage with blend OFF + depth-write (cutout)
// so it stops overdrawing. Default OFF (keeps current soft-blend look).
inline bool veg_cutout_enabled() {
    static const bool on = [] {
        const char* e = std::getenv("OMSI_VEG_CUTOUT");
        return e && e[0] == '1';
    }();
    return on;
}

// EnvCB (root constants b2) is SPLIT so the per-frame global part is uploaded ONCE per frame and
// only the per-object slice changes per draw. Previously all 56 floats were re-uploaded for every
// draw call (13k+ draws) = pure CPU overhead. The HLSL cbuffer layout is UNCHANGED:
//   float idx 0..10 : per-object  (env_strength, material_mode, highlight, hl_rgb, uv, alpha, point, opacity)
//   float idx 11    : ambient_scale   (global)
//   float idx 12    : light_count     (global)
//   float idx 13    : alphaRef / 255  (per material)
//   float idx 14    : opacityMap bound (per material)
//   float idx 15    : detail distances far edge in m (per material, 0 = 80)
//   float idx 16..47: 4 lights        (global)
//   float idx 48..55: sun dir/shadow/color (global)
// idx 11/12 are global but are re-sent here (same values) so a single 16-float write covers the
// material block: that keeps one SetGraphicsRoot32BitConstants call per draw.
inline void pack_env_object(float out[16], float env_strength, float material_mode, float highlight,
                            float hl_r, float hl_g, float hl_b, float uv_off_x, float uv_off_y,
                            float alpha_mode_f, float point_sample, float opacity, float ambient_scale,
                            float light_count, float alpha_ref, float opacity_map_on, float detail_distance) {
    out[0] = env_strength;
    out[1] = material_mode;
    out[2] = highlight;
    out[3] = hl_r;
    out[4] = hl_g;
    out[5] = hl_b;
    out[6] = uv_off_x;
    out[7] = uv_off_y;
    out[8] = alpha_mode_f;
    out[9] = point_sample;
    out[10] = opacity;
    out[11] = ambient_scale;
    out[12] = light_count;
    out[13] = alpha_ref;
    out[14] = opacity_map_on;
    out[15] = detail_distance;
}

// A Rain_Window_* pane's constants (rain_glass_hlsl.inc says what each carries there)
inline void pack_window_weather(const HelloO3dRenderer::Impl& d, float out[16], bool own, bool mirror_pass) {
    const auto& w = d.window_weather;
    out[0] = own ? w.mist : 0.f;
    out[1] = d.sw.env_set && d.sw.env.precip_type == 2 ? 7.f : 6.f;
    out[2] = own ? w.defrost : 0.f;
    out[3] = own ? w.vel[0] : 0.f;
    out[4] = own ? w.vel[1] : 0.f;
    out[5] = own ? w.heading : 0.f;
    out[9] = own && w.eye_inside && !mirror_pass ? 1.f : 0.f;
    // (the scripts let the film show at a little over half at most)
    out[10] = (std::min)(1.f, out[10] * 1.8f);
}

// 45 floats covering EnvCB indices 11..55 (out[i] maps to cbuffer index 11 + i).
inline void pack_env_globals(float out[49], float ambient_scale, int light_count, const float lights[4][8],
                             const float sun_dir[3], const float sun_color[3], float sun_shadow_enable,
                             float night_blend, float wind_x, float wind_y, float time_s,
                             float wetness = 0.f) {
    for (int i = 0; i < 49; ++i) out[i] = 0.f;
    out[45] = night_blend; // idx 56
    out[46] = wind_x;      // idx 57
    out[47] = wind_y;      // idx 58
    out[48] = time_s;      // idx 59
    out[0] = ambient_scale;                   // idx 11
    out[1] = static_cast<float>(light_count);  // idx 12
    // out[2..4] = idx 13..15 pad
    for (int li = 0; li < 4; ++li) {
        const int a = 5 + li * 4;  // idx 16 + li*4
        out[a + 0] = lights[li][0];
        out[a + 1] = lights[li][1];
        out[a + 2] = lights[li][2];
        out[a + 3] = lights[li][3];
        const int b = 21 + li * 4; // idx 32 + li*4
        out[b + 0] = lights[li][4];
        out[b + 1] = lights[li][5];
        out[b + 2] = lights[li][6];
        out[b + 3] = lights[li][7];
    }
    out[37] = sun_dir[0];          // idx 48
    out[38] = sun_dir[1];
    out[39] = sun_dir[2];
    out[40] = sun_shadow_enable;
    out[41] = sun_color[0];
    out[42] = sun_color[1];
    out[43] = sun_color[2];
    out[44] = wetness; // idx 55 gSunPad: rain wetness for the wet_ok batches
}

} // namespace

void HelloO3dRenderer::render() {
    if (!impl_) return;
    if (gl_) {
        gl_render();
        return;
    }
    auto& d = *impl_;
    wait_frame_slot();
    const auto frame_t0 = std::chrono::steady_clock::now();

    // Reset per-frame diagnostic fields. These are intentionally cheap enough to
    // leave enabled for the profiling run; only a compact report is emitted.
    ++d.variant_frame;
    if (d.lite_making && d.lite_making->done.load(std::memory_order_acquire)) d.lite = std::move(d.lite_making); // (see LitePsos)
    if (d.bus_twins_making && d.bus_twins_making->done.load(std::memory_order_acquire)) d.bus_twins = std::move(d.bus_twins_making);
    if (d.lite_simple_making && d.lite_simple_making->done.load(std::memory_order_acquire)) d.lite_simple = std::move(d.lite_simple_making);
    if (d.vb_pool) {
        std::lock_guard<std::mutex> vlk(d.vb_pool->mu);
        d.vb_pool->frame_now = d.variant_frame;
    }
    (void)0; // (the [matl_change] / CTC variant upload budget: one texture a frame)
    d.perf_wait_texture_ms = 0.0;
    d.perf_wait_frame_ms = 0.0;
    d.perf_populate_ms = 0.0;
    d.perf_cull_ms = 0.0;
    d.perf_sort_ms = 0.0;
    d.perf_classify_ms = 0.0;
    d.perf_record_ms = 0.0;
    d.perf_submit_ms = 0.0;
    d.perf_present_ms = 0.0;
    d.perf_chunks_tested = 0;
    d.perf_chunks_visible = 0;
    d.perf_chunks_culled = 0;
    d.perf_tiles_seen = 0;
    d.perf_tiles_visible = 0;
    d.perf_vertices_visible = 0;
    d.perf_indices_visible = 0;
    d.perf_geometry_bytes_visible = 0;
    d.perf_material_batches = 0;
    d.perf_draws = 0;
    d.perf_vb_binds = 0;
    d.perf_instance_slots = 0;
    d.perf_instanced_draws = 0;
    d.perf_visible_objects_est = 0;
    d.perf_instance_cap = 0;
    d.perf_instance_overflow = 0;
    d.perf_cb_slots_used = 0;
    d.perf_cb_slots_cap = 0;

    // Triple-buffered FrameResources: wait only for the slot we are about to reuse.
    wait_for_previous_frame();
    last_drawn_frame_index_ = frame_index_;

    const auto populate_t0 = std::chrono::steady_clock::now();
    plant_tree_crowns();
    populate_command_list();
    d.perf_populate_ms =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - populate_t0).count();

    auto& fr = d.frames[frame_index_];
    const auto submit_t0 = std::chrono::steady_clock::now();
    flush_proc_uploads();
    {
        // the shadow cascades (recorded on a worker) before the picture that samples them; then the picture's
        // head and the parallel-recorded opaque parts (when this frame had them), then its main list
        ID3D12CommandList* lists[2 + 1 + HelloO3dRenderer::Impl::kRecWorkers]{};
        UINT n = 0;
        if (d.csm_list_this_frame && d.csm_list[frame_index_]) lists[n++] = d.csm_list[frame_index_].Get();
        d.csm_list_this_frame = false;
        for (auto* l : d.rec_pre)
            if (n < 1 + 1 + HelloO3dRenderer::Impl::kRecWorkers) lists[n++] = l;
        d.rec_pre.clear();
        lists[n++] = fr.command_list.Get();
        const GpuSlow slow("picture handed over");
        d.queue->ExecuteCommandLists(n, lists);
    }
    const UINT64 draw_fence = d.fence_value++;
    throw_hr(d.queue->Signal(d.fence.Get(), draw_fence), "draw Signal");
    fr.fence_value = draw_fence;
    d.perf_submit_ms =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - submit_t0).count();

    if (!d.pending_screenshot_path.empty()) {
        // Screenshots need the GPU finished; rare path â€” full wait is OK here.
        if (d.fence->GetCompletedValue() < draw_fence) {
            throw_hr(d.fence->SetEventOnCompletion(draw_fence, d.fence_event), "screenshot fence");
            WaitForSingleObject(d.fence_event, INFINITE);
        }
        const auto path = d.pending_screenshot_path;
        d.pending_screenshot_path.clear();
        save_screenshot_bmp(path);
    }

    // Runtime VSync: Present(1) waits for monitor refresh; Present(0)+ALLOW_TEARING for uncapped.
    // Default from FELIX_O3D_VSYNC=1 env, overridable via set_vsync().
    static bool env_inited = false;
    if (!env_inited) {
        const char* env = std::getenv("FELIX_O3D_VSYNC");
        // Only a default: a saved/explicit set_vsync() choice (called before the first frame) wins.
        if (env && env[0] == '1' && !d.vsync_explicit) d.present_sync_interval = 1u;
        env_inited = true;
    }
    const UINT sync = d.present_sync_interval ? 1u : 0u;
    const auto present_t0 = std::chrono::steady_clock::now();
    if (const HRESULT hr = d.swapchain->Present(sync, (sync == 0 && d.allow_tearing) ? DXGI_PRESENT_ALLOW_TEARING : 0u); FAILED(hr)) {
        char b[96]; // (a card that went away says so here, and no frame works after that)
        std::snprintf(b, sizeof(b), "Present 0x%08lX, device 0x%08lX", static_cast<unsigned long>(hr), static_cast<unsigned long>(d.device->GetDeviceRemovedReason()));
        throw std::runtime_error(b);
    }
    d.perf_present_ms =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - present_t0).count() + d.frame_slot_wait_ms;
    d.frame_slot_taken = false;
    d.frame_slot_wait_ms = 0.0;

    const double frame_ms =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - frame_t0).count();

    ++d.perf_report_frames;
    d.perf_sum_frame_ms += frame_ms;
    d.perf_sum_gpu_ms += d.perf_last_gpu_ms;
    d.perf_sum_populate_ms += d.perf_populate_ms;
    d.perf_sum_cull_ms += d.perf_cull_ms;
    d.perf_sum_sort_ms += d.perf_sort_ms;
    d.perf_sum_classify_ms += d.perf_classify_ms;
    d.perf_sum_record_ms += d.perf_record_ms;
    d.perf_sum_submit_ms += d.perf_submit_ms;
    d.perf_sum_present_ms += d.perf_present_ms;
    d.perf_sum_wait_texture_ms += d.perf_wait_texture_ms;
    d.perf_sum_wait_frame_ms += d.perf_wait_frame_ms;
    d.perf_sum_tested += d.perf_chunks_tested;
    d.perf_sum_visible += d.perf_chunks_visible;
    d.perf_sum_culled += d.perf_chunks_culled;
    d.perf_sum_tiles += d.perf_tiles_seen;
    d.perf_sum_tiles_visible += d.perf_tiles_visible;
    d.perf_sum_vertices += d.perf_vertices_visible;
    d.perf_sum_indices += d.perf_indices_visible;
    d.perf_sum_geometry_bytes += d.perf_geometry_bytes_visible;
    d.perf_sum_batches += d.perf_material_batches;
    d.perf_sum_draws += d.perf_draws;
    d.perf_sum_vb_binds += d.perf_vb_binds;
    d.perf_sum_instance_slots += d.perf_instance_slots;
    d.perf_sum_instanced_draws += d.perf_instanced_draws;
    d.perf_max_frame_ms = (std::max)(d.perf_max_frame_ms, frame_ms);
    d.perf_max_gpu_ms = (std::max)(d.perf_max_gpu_ms, d.perf_last_gpu_ms);

    if (d.perf_report_frames >= 60) {
        const double n = static_cast<double>(d.perf_report_frames);
        std::ostringstream o;
        o << std::fixed << std::setprecision(3);
        o << "PERF60 "
          << "cpu_avg=" << (d.perf_sum_frame_ms / n)
          << " cpu_max=" << d.perf_max_frame_ms
          << " gpu_avg=" << (d.perf_sum_gpu_ms / n)
          << " gpu_max=" << d.perf_max_gpu_ms
          << " gpu_scene=" << d.perf_last_gpu_scene_ms
          << " gpu_ui=" << d.perf_last_gpu_ui_ms
          << " wait_tex=" << (d.perf_sum_wait_texture_ms / n)
          << " wait_fence=" << (d.perf_sum_wait_frame_ms / n)
          << " populate=" << (d.perf_sum_populate_ms / n)
          << " cull=" << (d.perf_sum_cull_ms / n)
          << " sort=" << (d.perf_sum_sort_ms / n)
          << " classify=" << (d.perf_sum_classify_ms / n)
          << " record=" << (d.perf_sum_record_ms / n)
          << " submit=" << (d.perf_sum_submit_ms / n)
          << " present=" << (d.perf_sum_present_ms / n)
          << " tested=" << (d.perf_sum_tested / d.perf_report_frames)
          << " visible=" << (d.perf_sum_visible / d.perf_report_frames)
          << " culled=" << (d.perf_sum_culled / d.perf_report_frames)
          << " tiles=" << (d.perf_sum_tiles / d.perf_report_frames)
          << " tile_visible=" << (d.perf_sum_tiles_visible / d.perf_report_frames)
          << " verts=" << (d.perf_sum_vertices / d.perf_report_frames)
          << " indices=" << (d.perf_sum_indices / d.perf_report_frames)
          << " geom_MB=" << (static_cast<double>(d.perf_sum_geometry_bytes) / n / (1024.0 * 1024.0))
          << " batches=" << (d.perf_sum_batches / d.perf_report_frames)
          << " draws=" << (d.perf_sum_draws / d.perf_report_frames)
          << " vb_binds=" << (d.perf_sum_vb_binds / d.perf_report_frames)
          << " inst_slots=" << (d.perf_sum_instance_slots / d.perf_report_frames)
          << " inst_draws=" << (d.perf_sum_instanced_draws / d.perf_report_frames);
        omsi::log::info(o.str());
        if (!d.perf_hotspots.empty()) omsi::log::info(d.perf_hotspots);

        d.perf_report_frames = 0;
        d.perf_sum_frame_ms = 0.0;
        d.perf_sum_gpu_ms = 0.0;
        d.perf_max_frame_ms = 0.0;
        d.perf_max_gpu_ms = 0.0;
        d.perf_sum_populate_ms = 0.0;
        d.perf_sum_cull_ms = 0.0;
        d.perf_sum_sort_ms = 0.0;
        d.perf_sum_classify_ms = 0.0;
        d.perf_sum_record_ms = 0.0;
        d.perf_sum_submit_ms = 0.0;
        d.perf_sum_present_ms = 0.0;
        d.perf_sum_wait_texture_ms = 0.0;
        d.perf_sum_wait_frame_ms = 0.0;
        d.perf_sum_tested = 0;
        d.perf_sum_visible = 0;
        d.perf_sum_culled = 0;
        d.perf_sum_tiles = 0;
        d.perf_sum_tiles_visible = 0;
        d.perf_sum_vertices = 0;
        d.perf_sum_indices = 0;
        d.perf_sum_geometry_bytes = 0;
        d.perf_sum_batches = 0;
        d.perf_sum_draws = 0;
        d.perf_sum_vb_binds = 0;
        d.perf_sum_instance_slots = 0;
        d.perf_sum_instanced_draws = 0;
    }
}

void HelloO3dRenderer::populate_command_list() {
    auto& d = *impl_;
    const auto pop_t0 = std::chrono::steady_clock::now();
    flush_deferred_upload_reset();
    wait_pending_texture_uploads();
    pump_surface_maps();
    auto& fr = d.frames[frame_index_];
    // This FrameResource is free (wait_for_previous_frame already waited its fence).
    throw_hr(fr.allocator->Reset(), "allocator reset");
    throw_hr(fr.command_list->Reset(fr.allocator.Get(), d.pipeline_state.Get()), "cmd reset");
    d.instance_write_cursor = 0; // P6: restart instance region for this frame

    D3D12_VIEWPORT scene_vp{};
    D3D12_RECT scene_sc{};
    scene_viewport_rect(width_, height_, scene_vp, scene_sc);

    ID3D12DescriptorHeap* heaps[] = {d.srv_heap.Get()};

    // ---- Scene cache: same view + same scene epoch -> copy the last image, draw only the UI -------
    if (d.pending_tex_upload_fence != d.scene_last_tex_fence) {
        d.scene_last_tex_fence = d.pending_tex_upload_fence; // a texture finished/started uploading
        // only the picture is stale: no chunk's cull data changes with a texture. (cull_epoch re-read every
        // chunk, on most frames while textures stream). FEDITOR_TEX_RECULL=1: as before
        static const bool s_tex_recull = std::getenv("FEDITOR_TEX_RECULL") != nullptr;
        if (s_tex_recull) {
            scene_dirty(d, "texture upload");
        } else {
            ++d.scene_epoch;
            d.scene_dirty_why = "texture upload";
        }
    }
    {
        // Highlights are cleared and set again every frame by the editor: compare the final set.
        // (the setters keep the sum: thousands of path rails are highlighted, walking them was 0.4 ms)
        const std::uint64_t h = d.highlight_hash;
        static std::uint64_t s_hl = 0;
        if (h != s_hl) ++d.rail_epoch;
        scene_dirty_if(d, s_hl, h, "highlight");
    }
    {
        static const bool trace_vis = std::getenv("OMSI_TRACE_SCENE_CACHE") != nullptr;
        static std::uint64_t s_net = 0;
        for (const auto& [ci, before] : d.vis_before) {
            if (ci >= d.mesh_chunks.size() || d.mesh_chunks[ci].meta.visible == before) continue;
            scene_dirty_chunk(d, ci, "visible");
            if (trace_vis && (++s_net % 100u) == 1u)
                omsi::log::info("scene dirty visible chunk=" + std::to_string(ci) + " -> " +
                                (d.mesh_chunks[ci].meta.visible ? "1 " : "0 ") + d.mesh_chunks[ci].meta.mesh_file +
                                " (net changes " + std::to_string(s_net) + ")");
        }
        d.vis_before.clear();
        ++d.vis_round;
    }
    const std::int64_t now_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
                                    std::chrono::steady_clock::now().time_since_epoch())
                                    .count();
    ID3D12Resource* backbuffer = d.render_targets[frame_index_].Get();
    const D3D12_RESOURCE_DESC bb_desc = backbuffer->GetDesc();
    static const bool cache_off = [] {
        const char* e = std::getenv("OMSI_SCENE_CACHE");
        return e && e[0] == '0';
    }();
    static const bool trace_cache = std::getenv("OMSI_TRACE_SCENE_CACHE") != nullptr;
    // (the eye may move by less than the floats of that matrix show: see set_view_exact)
    bool same_eye = d.scene_cache_exact == d.view_exact;
    for (int k = 0; k < 3 && same_eye && d.view_exact; ++k)
        same_eye = std::fabs((d.eye_hi[k] - d.scene_cache_eye[k]) + (d.eye_lo[k] - d.scene_cache_eye[3 + k])) <=
                   HelloO3dRenderer::Impl::kSamePlace;
    const bool same_view = same_eye && std::memcmp(&d.scene_cache_vp, &d.view_proj_transposed_, sizeof(XMFLOAT4X4)) == 0 &&
                           std::memcmp(d.scene_cache_cam, d.camera_world_pos, sizeof d.scene_cache_cam) == 0;
    // Nothing moves (camera, scene, wind, water, rain): the next frames are drawn shifted by parts of a pixel and
    // averaged - finer than any MSAA - then the finished picture is kept.
    const bool moving_content = (d.frame_drew_sway && (d.wind_x * d.wind_x + d.wind_y * d.wind_y) > 0.0025f) || d.frame_drew_water ||
                                (d.sw.env_set && d.sw.env.precip_type > 0 && d.sw.env.precip_intensity > 0.f);
    // FSR 3.1: every frame a part of a pixel off, and drawn until a still picture has them all
    const bool temporal = d.temporal.ready() && d.look.ready() && d.view_exact && d.has_view_proj_ && d.scene_color[frame_index_];
    const bool settling = temporal && d.temporal.settling(same_view && d.scene_prev_epoch == d.scene_epoch);
    const bool still = !temporal && d.gfx.still_aa && d.look.ready() && !cache_off && same_view && d.scene_prev_epoch == d.scene_epoch &&
                       std::memcmp(&d.scene_prev_vp, &d.view_proj_transposed_, sizeof(XMFLOAT4X4)) == 0 && !moving_content;
    if (!still) d.still_frames = 0;
    const bool still_more = still && d.still_frames < HelloO3dRenderer::Impl::kStillFrames;
    bool reuse = false;
    if (!still_more && !settling && !cache_off && d.scene_cache_valid && d.scene_cache && d.pending_screenshot_path.empty() &&
        d.scene_cache_w == static_cast<UINT>(bb_desc.Width) && d.scene_cache_h == bb_desc.Height &&
        d.scene_cache_epoch == d.scene_epoch && same_view) {
        // Time-animated content keeps a reduced redraw rate; a static scene only the 500 ms refresh.
        const bool wind = d.frame_drew_sway && (d.wind_x * d.wind_x + d.wind_y * d.wind_y) > 0.0025f;
        const bool precip = d.sw.env_set && d.sw.env.precip_type > 0 && d.sw.env.precip_intensity > 0.f;
        const bool fast_anim = wind || d.frame_drew_water || precip;
        const bool clouds = d.sw.env_set && d.sw.env.cloud_type >= 1 && d.sw.env.cloud_cover > 0.01f &&
                            d.sw.env.cloud_wind_speed > 0.01f;
        // 30 Hz rain (at 15 the streaks and the ripples on the road jumped), 15 Hz sway/water, 8 Hz clouds
        const double max_age_ms = precip ? 32.0 : fast_anim ? 66.0 : (clouds ? 125.0 : 500.0);
        reuse = static_cast<double>(now_ns - d.scene_last_full_ns) / 1e6 < max_age_ms;
    }
    if (trace_cache && (d.scene_reused_frames + d.scene_full_frames) % 300u == 0u)
        omsi::log::info("scene cache reused=" + std::to_string(d.scene_reused_frames) + " full=" +
                        std::to_string(d.scene_full_frames) + " last_dirty=" + d.scene_dirty_why +
                        " same_view=" + std::to_string(same_view ? 1 : 0) + " sway=" +
                        std::to_string(d.frame_drew_sway ? 1 : 0) + " water=" + std::to_string(d.frame_drew_water ? 1 : 0));
    if (reuse) {
        ++d.scene_reused_frames;
        d.perf_chunks_visible = d.perf_chunks_tested = d.perf_chunks_culled = 0;
        D3D12_RESOURCE_BARRIER b[2]{};
        UINT nb = 0;
        b[nb++] = dx12_transition_barrier(backbuffer, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_COPY_DEST);
        if (d.scene_cache_state != D3D12_RESOURCE_STATE_COPY_SOURCE) {
            b[nb++] = dx12_transition_barrier(d.scene_cache.Get(), d.scene_cache_state, D3D12_RESOURCE_STATE_COPY_SOURCE);
            d.scene_cache_state = D3D12_RESOURCE_STATE_COPY_SOURCE;
        }
        fr.command_list->ResourceBarrier(nb, b);
        d.stamps_full[frame_index_] = d.stamps_csm[frame_index_] = false;
        const UINT q0 = frame_index_ * HelloO3dRenderer::kGpuStampCount;
        if (d.timestamp_query_heap) fr.command_list->EndQuery(d.timestamp_query_heap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, q0);
        fr.command_list->CopyResource(backbuffer, d.scene_cache.Get());
        b[0] = dx12_transition_barrier(backbuffer, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_RENDER_TARGET);
        fr.command_list->ResourceBarrier(1, b);
        if (d.timestamp_query_heap)
            fr.command_list->EndQuery(d.timestamp_query_heap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, q0 + 1u);
        const D3D12_CPU_DESCRIPTOR_HANDLE back_rtv =
            offset_cpu_handle(d.rtv_heap->GetCPUDescriptorHandleForHeapStart(), rtv_descriptor_size_, frame_index_);
        fr.command_list->SetDescriptorHeaps(1, heaps);
        fr.command_list->OMSetRenderTargets(1, &back_rtv, FALSE, nullptr);
        fr.command_list->RSSetViewports(1, &scene_vp);
        fr.command_list->RSSetScissorRects(1, &scene_sc);
        if (ultralight_overlay_) ultralight_overlay_->upload_texture(fr.command_list.Get());
        if (imgui_overlay_) imgui_overlay_->render_dx12(fr.command_list.Get());
        if (d.timestamp_query_heap && fr.timestamp_readback) {
            fr.command_list->EndQuery(d.timestamp_query_heap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, q0 + 2u);
            fr.command_list->ResolveQueryData(d.timestamp_query_heap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, q0,
                                              HelloO3dRenderer::kGpuStampCount, fr.timestamp_readback.Get(), 0);
        }
        b[0] = dx12_transition_barrier(backbuffer, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PRESENT);
        fr.command_list->ResourceBarrier(1, b);
        throw_hr(fr.command_list->Close(), "cmd close (scene cache)");
        return;
    }
    ++d.scene_full_frames;
    d.fps.begin(frame_index_);
    // Save this frame's image when the view and scene were already the same as the last full frame
    // (the next frames are likely to reuse it); while moving there is nothing to keep.
    const bool save_cache = !cache_off && same_view && d.scene_prev_epoch == d.scene_epoch &&
                            std::memcmp(&d.scene_prev_vp, &d.view_proj_transposed_, sizeof(XMFLOAT4X4)) == 0;
    d.scene_prev_epoch = d.scene_epoch;
    d.scene_prev_vp = d.view_proj_transposed_;
    if (!same_view || d.scene_cache_epoch != d.scene_epoch) d.scene_cache_valid = false;
    std::memcpy(&d.scene_cache_vp, &d.view_proj_transposed_, sizeof(XMFLOAT4X4));
    std::memcpy(d.scene_cache_cam, d.camera_world_pos, sizeof d.scene_cache_cam);
    d.scene_cache_exact = d.view_exact;
    std::memcpy(d.scene_cache_eye, d.eye_hi, sizeof d.eye_hi);
    std::memcpy(d.scene_cache_eye + 3, d.eye_lo, sizeof d.eye_lo);
    const std::uint64_t frame_epoch = d.scene_epoch;
    struct RestoreVp { // the camera's own matrix again when the frame is recorded
        XMFLOAT4X4& m;
        XMFLOAT4X4 keep;
        ~RestoreVp() { m = keep; }
    } restore_vp{d.view_proj_transposed_, d.view_proj_transposed_}, restore_rot{d.view_rot_proj_transposed_, d.view_rot_proj_transposed_};
    int accum = 0;
    if (temporal)
        d.temporal.begin(d.view_proj_transposed_, d.view_rot_proj_transposed_, d.eye_hi, d.eye_lo, d.camera_forward, d.camera_fov_y, d.scene_w, d.scene_h);
    else
        d.temporal.forget();
    if (still) {
        accum = (std::min)(++d.still_frames, HelloO3dRenderer::Impl::kStillFrames);
        if (d.scene_w > 0 && d.scene_h > 0) {
            auto halton = [](int i, int b) {
                float f = 1.f, r = 0.f;
                for (; i > 0; i /= b) {
                    f /= static_cast<float>(b);
                    r += f * static_cast<float>(i % b);
                }
                return r;
            };
            const int n = d.still_frames % HelloO3dRenderer::Impl::kStillFrames;
            const float jx = (halton(n + 1, 2) - 0.5f) * 2.f / static_cast<float>(d.scene_w);
            const float jy = (halton(n + 1, 3) - 0.5f) * 2.f / static_cast<float>(d.scene_h);
            for (XMFLOAT4X4* const vp : {&d.view_proj_transposed_, &d.view_rot_proj_transposed_}) {
                auto& m = vp->m;
                for (int c = 0; c < 4; ++c) {
                    m[0][c] += jx * m[3][c];
                    m[1][c] += jy * m[3][c];
                }
            }
        }
    }
    d.scene_last_full_ns = now_ns;
    d.frame_drew_sway = false;
    d.frame_drew_water = d.sw.water_index_count > 0 || d.street_water.picture;
    // CSM depth pass before color (uses upper half of instance ring).
    int csm_cascade_now = -1, csm_cascade_also = -1;
    bool csm_pending = false;
    d.csm_list_this_frame = false;
    (void)ensure_csm_resources(d);
    if (d.shadow_cb_base_cpu) {
        // this frame's shadow CB, starting from the last frame's (the cascades not redrawn keep their matrices)
        std::uint8_t* const prev = d.shadow_cb_cpu;
        d.shadow_cb_cpu = d.shadow_cb_base_cpu + static_cast<std::size_t>(frame_index_) * HelloO3dRenderer::Impl::kShadowCbFrameBytes;
        d.shadow_cb_gpu = d.shadow_cb_base_gpu + static_cast<UINT64>(frame_index_) * HelloO3dRenderer::Impl::kShadowCbFrameBytes;
        if (prev && prev != d.shadow_cb_cpu) std::memcpy(d.shadow_cb_cpu, prev, 272);
    }
    if (d.csm_ready && d.sun_shadow_enable > 0.5f && d.shadow_paused) {
        // editor move in progress: keep the shadow maps and their matrices exactly as they are
    } else if (d.csm_ready && d.sun_shadow_enable > 0.5f) {
        // Re-render shadow cascades every OTHER frame. The shadow map + light matrices stay
        // consistent between frames (both skipped together), so sampling is valid; shadows lag
        // one frame, which is imperceptible while moving but halves the shadow GPU cost â€” the
        // single largest GPU cost at high refresh.
        static std::uint32_t s_csm_tick = 0;
        // One cascade a frame: the near one every second frame, the middle and far ones by turns on the
        // others - the same refresh for the near shadows, and no frame carries all three (with 400 AI cars
        // moving every cascade was stale: 13 ms more on every second frame, the 1 % lows at 16 fps)
        const std::uint32_t t = ++s_csm_tick;
        // near every 2nd frame, middle every 4th, far (the most casters: 4-10 ms waited for on the main thread
        // with 4 tiles streamed) every 8th; one frame in 8 draws no cascade. Each cascade's matrices change only
        // with its own map, so a cascade not drawn this frame stays consistent.
        if (d.shadow_dir_dirty) {
            // the sun stepped (Impl::shadow_sun_dir): all cascades this frame, so no cascade samples a map
            // drawn for the old direction with a matrix fitted to the new one
            d.shadow_dir_dirty = false;
            csm_cascade_now = -1;
            csm_pending = true;
        } else {
            // The near cascade every frame (redrawn only when stale - something in it moved): drawn every second
            // frame, the shadows of the moving AI cars stood still one frame in two and jumped - they flickered
            // and popped over the cars while they drove. The middle and far ones keep their turns.
            // (the middle one every second frame: every fourth, the shadows of the cars 18-80 m off stood still
            //  three frames and jumped - they flickered behind the cars)
            csm_cascade_now = 0;
            if ((t & 1u) == 1u) csm_cascade_also = 1;
            else if ((t & 7u) == 2u) csm_cascade_also = 2;
            csm_pending = true; // recorded on a worker below, once the terrain LOD is decided
        }
    } else if (d.csm_ready) {
        update_csm_matrices(d);
    }

    fr.command_list->SetDescriptorHeaps(1, heaps);
    draw_haze_picture(d, fr.command_list.Get(), frame_index_);
    fr.command_list->SetGraphicsRootSignature(d.root_signature.Get());
    upload_street_water(d, fr.command_list.Get(), frame_index_);
    upload_room_pictures(d, fr.command_list.Get());
    // Partition CB ring per in-flight frame so frame N cannot stomp frame N-1 matrices/textures.
    {
        const std::uint32_t slots_per_frame = kSceneCbSlotCount / kFrameCount;
        d.scene_cb_slot = frame_index_ * slots_per_frame;
    }
    // The scene at its own size (Escala de render); the picture passes bring it to the window before the UI.
    const bool use_look = d.look.ready() && d.scene_color[frame_index_];
    scene_viewport_rect(d.scene_w, d.scene_h, scene_vp, scene_sc);
    fr.command_list->RSSetViewports(1, &scene_vp);
    fr.command_list->RSSetScissorRects(1, &scene_sc);

    const bool use_msaa = scene_msaa_active();
    const bool use_smaa = !temporal && scene_postfx_active() && (!use_look || d.gfx.post_aa == static_cast<int>(omsi::PostAa::Smaa));
    const bool use_scene_rt = use_look || use_smaa;
    ID3D12Resource* color_target = use_msaa ? d.msaa_color.Get()
                                 : use_scene_rt ? d.scene_color[frame_index_].Get()
                                                : d.render_targets[frame_index_].Get();

    D3D12_RESOURCE_BARRIER barrier{};
    if (!use_msaa && !use_scene_rt) {
        barrier = dx12_transition_barrier(color_target, D3D12_RESOURCE_STATE_PRESENT,
                                          D3D12_RESOURCE_STATE_RENDER_TARGET);
        fr.command_list->ResourceBarrier(1, &barrier);
    }

    D3D12_CPU_DESCRIPTOR_HANDLE rtv_handle =
        use_msaa ? d.msaa_rtv_cpu
                 : use_scene_rt ? d.scene_rtv_cpu[frame_index_]
                                : offset_cpu_handle(d.rtv_heap->GetCPUDescriptorHandleForHeapStart(),
                                                    rtv_descriptor_size_, frame_index_);
    fr.command_list->OMSetRenderTargets(1, &rtv_handle, FALSE, &d.dsv_cpu);
    d.main_rtv_cpu = rtv_handle; // light shafts rebind this RTV with the read-only depth view

    const float clear_color[] = {d.clear_rgb[0], d.clear_rgb[1], d.clear_rgb[2], 1.f};
    fr.command_list->ClearRenderTargetView(rtv_handle, clear_color, 0, nullptr);
    // Reverse-Z: clear to far (0). Scene PSOs use GREATER_EQUAL (nearâ‰ˆ1).
    fr.command_list->ClearDepthStencilView(d.dsv_cpu, D3D12_CLEAR_FLAG_DEPTH, 0.f, 0, 0, nullptr);

    // OpenOMSI-style sky dome: before all colour, after the depth prepass (record_ground). Its resources here, as that may
    // run on another thread.
    const bool sky_there = d.sky_enabled && d.has_view_proj_ && ensure_sky_resources(d);

    if (d.csm_ready && d.shadow_cb_gpu) {
        fr.command_list->SetGraphicsRootConstantBufferView(4, d.shadow_cb_gpu);
        fr.command_list->SetGraphicsRootDescriptorTable(5, d.csm_srv_gpu);
    }

    float env_globals_frame[45]{}; // (the same state is set again on the parallel / tail lists)
    // EnvCB global half (sun/lights/ambient) â€” set ONCE per frame. Root signature is the scene
    // signature here (sky restored it). Per draw we only write [0..10].
    {
        static const auto s_t0 = std::chrono::steady_clock::now();
        const float time_s = std::chrono::duration<float>(std::chrono::steady_clock::now() - s_t0).count();
        d.temporal.sway_time = time_s;
        float env_globals[49];
        pack_env_globals(env_globals, d.ambient_scale, d.scene_light_count, d.scene_lights, d.sun_dir,
                         d.sun_color, d.sun_shadow_enable, d.night_blend, d.wind_x, d.wind_y, time_s, d.rain_wetness);
        fr.command_list->SetGraphicsRoot32BitConstants(2, 45, env_globals, 11);
        std::memcpy(env_globals_frame, env_globals, sizeof(env_globals_frame));
        // night/wind/time live in ShadowCB.gEnvExtra (byte 256): root constants are at the 64-DWORD limit.
        if (d.shadow_cb_cpu) std::memcpy(d.shadow_cb_cpu + 256, env_globals + 45, 4 * sizeof(float));
        const float fog_w = d.fog_cb();
        if (d.shadow_cb_cpu) std::memcpy(d.shadow_cb_cpu + 252, &fog_w, sizeof(float)); // gCamForward.w
        if (d.shadow_cb_cpu) {
            std::memcpy(d.shadow_cb_cpu + 204, &d.sky_horizon[0], sizeof(float));     // gCascadeSplits.w
            std::memcpy(d.shadow_cb_cpu + 224, &d.sky_horizon[1], 2 * sizeof(float)); // gShadowBias.xy
        }
        write_road_mirror_cb(d); // (gMirVP, gMirCfg: the picture the wet road mirrors)
        static_assert(sizeof(d.bus_box) == kMirCbOffset - kBusCbOffset);
        if (d.shadow_cb_cpu) std::memcpy(d.shadow_cb_cpu + kBusCbOffset, d.bus_box, sizeof(d.bus_box));
        if (d.shadow_cb_cpu && (d.xlight_dirty || d.xlight_cb_written != d.shadow_cb_cpu)) {
            if (d.xlight_blob.empty()) {
                const float info[4] = {0.f, 0.f, 0.f, 1.f};
                std::memcpy(d.shadow_cb_cpu + 272, info, sizeof(info));
            } else {
                std::memcpy(d.shadow_cb_cpu + 272, d.xlight_blob.data(), d.xlight_blob.size());
            }
            d.xlight_dirty = false;
            d.xlight_cb_written = d.shadow_cb_cpu;
        }
    }

    fr.command_list->SetPipelineState(d.pipeline_state.Get());
    fr.command_list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

    // GPU timestamps (bottom-of-pipe EndQuery). 0=after clear, 1=after scene, 2=after UI, 12=after the depth prepass,
    // 13=after the picture passes (what is left to 2 is the interface alone).
    if (d.timestamp_query_heap) {
        const UINT q0 = frame_index_ * HelloO3dRenderer::kGpuStampCount;
        fr.command_list->EndQuery(d.timestamp_query_heap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, q0);
    }

    DirectX::XMMATRIX cull_wvp = DirectX::XMMatrixIdentity();
    bool have_frustum = false;
    omsi::Frustum cull_frustum{};
    if (d.has_view_proj_) {
        const DirectX::XMMATRIX vp_t = DirectX::XMLoadFloat4x4(&d.view_proj_transposed_);
        static bool s_vp_raw = false;
        if (!s_vp_raw) {
            s_vp_raw = true;
            const auto& vp = d.view_proj_transposed_;
            omsi::log::info("VP_RAW row0=(" + std::to_string(vp._11) + "," + std::to_string(vp._12) + "," +
                            std::to_string(vp._13) + "," + std::to_string(vp._14) + ") row3=(" +
                            std::to_string(vp._41) + "," + std::to_string(vp._42) + "," +
                            std::to_string(vp._43) + "," + std::to_string(vp._44) + ")");
        }
        auto self_test = [](const omsi::Frustum& fr, DirectX::FXMMATRIX vp, DirectX::XMFLOAT3* out_n,
                            DirectX::XMFLOAT3* out_p) -> bool {
            DirectX::XMVECTOR det{};
            const DirectX::XMMATRIX inv = DirectX::XMMatrixInverse(&det, vp);
            DirectX::XMFLOAT3 n{}, f{};
            DirectX::XMStoreFloat3(&n, DirectX::XMVector3TransformCoord(DirectX::XMVectorSet(0.f, 0.f, 0.f, 1.f), inv));
            DirectX::XMStoreFloat3(&f, DirectX::XMVector3TransformCoord(DirectX::XMVectorSet(0.f, 0.f, 1.f, 1.f), inv));
            const float fx = f.x - n.x, fy = f.y - n.y, fz = f.z - n.z;
            const float fl = std::sqrt(fx * fx + fy * fy + fz * fz);
            if (fl <= 1.e-6f) return false;
            const float px = n.x + 10.f * fx / fl;
            const float py = n.y + 10.f * fy / fl;
            const float pz = n.z + 10.f * fz / fl;
            if (out_n) *out_n = n;
            if (out_p) *out_p = {px, py, pz};
            return omsi::point_in_frustum(fr, px, py, pz);
        };
        static int s_vp_mode = -1; // 0 = vp_t as-is, 1 = extra transpose
        const DirectX::XMMATRIX vp_x = DirectX::XMMatrixTranspose(vp_t);
        if (s_vp_mode < 0) {
            const omsi::Frustum f0 = omsi::extract_frustum_planes_dx(vp_t);
            const omsi::Frustum f1 = omsi::extract_frustum_planes_dx(vp_x);
            if (self_test(f0, vp_t, nullptr, nullptr)) s_vp_mode = 0;
            else if (self_test(f1, vp_x, nullptr, nullptr)) s_vp_mode = 1;
            else s_vp_mode = 0;
        }
        cull_wvp = (s_vp_mode == 0) ? vp_t : vp_x;
        cull_frustum = omsi::extract_frustum_planes_dx(cull_wvp);
        have_frustum = true;
        static unsigned gh_self_frames = 0;
        if ((++gh_self_frames % 120u) == 1u) {
            DirectX::XMFLOAT3 cam{}, test{};
            const bool inside = self_test(cull_frustum, cull_wvp, &cam, &test);
            omsi::log::info(std::string("frustum GH self-test ") + (inside ? "yes" : "NO") + " mode=" +
                            std::to_string(s_vp_mode) + " test=(" + std::to_string(test.x) + "," +
                            std::to_string(test.y) + "," + std::to_string(test.z) + ") cam=(" +
                            std::to_string(cam.x) + "," + std::to_string(cam.y) + "," + std::to_string(cam.z) +
                            ")");
        }
    }

    // Gribbâ€“Hartmann + p-vertex (DirectX NDC zâˆˆ[0,1], Near=row3). Terrain / flat tiles stay visible.
    // Screen-size cull: projected diameter / visible height = r / (dist * tan(fov/2)). Compared in squared form
    // (r^2 < k^2 * dist^2), so there is no sqrt and no extra transform - it reuses the world AABB below.
    // NOTE: path rails / decals / surfaces are size-exempt below, so .sco paths never vanish because of it.
    // (with the setting off, what would be under two pixels across - 1.2 measured on the picture - is left out all the
    // same: nothing of it is seen, and the small parts of far buses and street furniture were half of all draws)
    static const bool s_size_all = std::getenv("FEDITOR_DRAW_TINY") != nullptr; // (diagnostics)
    const float size_pct = (std::max)(d.min_screen_size_pct, s_size_all || d.scene_max_h < 200u ? 0.f : 200.f / static_cast<float>(d.scene_max_h));
    const float size_k = size_pct > 0.f ? size_pct * 0.01f * std::tan(d.camera_fov_y * 0.5f) : 0.f;
    const float size_k2 = size_k * size_k;
    // Row-vector view-projection (same convention as the WVP written in draw_chunk_batches) used to project
    // world AABB corners for the size test below.
    const DirectX::XMMATRIX size_vp = d.has_view_proj_
                                          ? DirectX::XMMatrixTranspose(DirectX::XMLoadFloat4x4(&d.view_proj_transposed_))
                                          : DirectX::XMMatrixIdentity();
    const float size_aspect = d.camera_aspect > 0.1f ? d.camera_aspect : 1.6f;
    const float size_frac = size_pct * 0.01f;
    using CullHot = HelloO3dRenderer::Impl::CullHot;
    using RI = HelloO3dRenderer::Impl;
    const auto cull_read = [](const GpuMeshChunk& chunk) -> CullHot {
        CullHot h;
        if (chunk.path_rail) {
            h.flags |= RI::kHotRail;
            if (!chunk.invert_color && !chunk.wireframe && !chunk.is_terrain && chunk.meta.mesh_file != "__terrain_tile__" &&
                chunk.meta.mesh_file != "__oo_terrain__")
                h.flags |= RI::kHotRailPlain;
        }
        if (!chunk.meta.visible || !chunk.vertex_buffer) return h;
        h.flags |= RI::kHotLive;
        if (!chunk_can_cast_shadow(chunk)) h.flags |= RI::kHotNoShadow;
        {
            // what walls never hide: drawn over everything, before the ground, see-through, or its vertices move
            bool no_hide = chunk.invert_color || chunk.wireframe || chunk.opacity < 0.995f || chunk.is_terrain ||
                           chunk.fixed_lit || chunk.path_rail || chunk.skin || chunk.detail_ready ||
                           chunk.render_phase == WorldRenderPhase::PreSurface || chunk.meta.mesh_file == "__oo_terrain__";
            for (const auto* list : {&chunk.opaque_batches, &chunk.alpha_batches, &chunk.alpha_nozwrite_batches})
                for (const auto& b : *list) no_hide = no_hide || b.no_zcheck;
            if (no_hide) h.flags |= RI::kHotNoHide;
        }
        h.size_scale = chunk.size_cull_scale;
        if (chunk.screen_space || chunk.meta.mesh_file == "__terrain_tile__") {
            h.flags |= RI::kHotAlways;
            return h;
        }
        float wminx, wminy, wminz, wmaxx, wmaxy, wmaxz;
        if (chunk.aabb_cache_valid &&
            std::memcmp(&chunk.aabb_cache_matrix, &chunk.local_world_transposed,
                        sizeof(DirectX::XMFLOAT4X4)) == 0) {
            // Same world matrix as last frame: reuse the cached world AABB (static chunks).
            wminx = chunk.aabb_cache_min[0];
            wminy = chunk.aabb_cache_min[1];
            wminz = chunk.aabb_cache_min[2];
            wmaxx = chunk.aabb_cache_max[0];
            wmaxy = chunk.aabb_cache_max[1];
            wmaxz = chunk.aabb_cache_max[2];
        } else {
            const DirectX::XMMATRIX world_t = DirectX::XMLoadFloat4x4(&chunk.local_world_transposed);
            const DirectX::XMMATRIX world = DirectX::XMMatrixTranspose(world_t);
            const float x0 = chunk.meta.bbox_min[0], y0 = chunk.meta.bbox_min[1], z0 = chunk.meta.bbox_min[2];
            const float x1 = chunk.meta.bbox_max[0], y1 = chunk.meta.bbox_max[1], z1 = chunk.meta.bbox_max[2];
            const float xs[2] = {x0, x1}, ys[2] = {y0, y1}, zs[2] = {z0, z1};
            wminx = 1.e30f, wminy = 1.e30f, wminz = 1.e30f;
            wmaxx = -1.e30f, wmaxy = -1.e30f, wmaxz = -1.e30f;
            for (float x : xs)
                for (float y : ys)
                    for (float z : zs) {
                        DirectX::XMFLOAT3 p{};
                        DirectX::XMStoreFloat3(&p,
                                               DirectX::XMVector3Transform(DirectX::XMVectorSet(x, y, z, 1.f), world));
                        wminx = (std::min)(wminx, p.x);
                        wminy = (std::min)(wminy, p.y);
                        wminz = (std::min)(wminz, p.z);
                        wmaxx = (std::max)(wmaxx, p.x);
                        wmaxy = (std::max)(wmaxy, p.y);
                        wmaxz = (std::max)(wmaxz, p.z);
                    }
            chunk.aabb_cache_matrix = chunk.local_world_transposed;
            chunk.aabb_cache_min[0] = wminx;
            chunk.aabb_cache_min[1] = wminy;
            chunk.aabb_cache_min[2] = wminz;
            chunk.aabb_cache_max[0] = wmaxx;
            chunk.aabb_cache_max[1] = wmaxy;
            chunk.aabb_cache_max[2] = wmaxz;
            chunk.aabb_cache_valid = true;
        }
        const bool huge_aabb =
            (std::max)({(wmaxx - wminx), (wmaxy - wminy), (wmaxz - wminz)}) > 300.f;
        // Render distance cull using the (cached) world AABB centre. Applies to scenery and
        // splines but NOT terrain (would leave holes at the horizon). Surface-bias chunks (path
        // rails) are also exempt: otherwise raising/tilting the camera culls them by 3D distance
        // even though the app-side visual radius keeps them "visible".
        // Huge meshes (>300 m on any axis: city blocks, road systems, one-piece TStatic sceneries)
        // are exempt too: their centre can be far while a big part of the mesh is still in view.
        if (!huge_aabb && !chunk.is_terrain && chunk.meta.mesh_file != "__oo_terrain__" && !chunk.surface_bias &&
            chunk.render_phase != WorldRenderPhase::Spline && chunk.render_phase != WorldRenderPhase::Surface)
            h.flags |= RI::kHotDistance;
        // Surface-bias chunks (path rails) and spline surfaces skip the frustum test: their AABB
        // is the whole road and rotating the camera could clip them out. Distance-cull is
        // already exempted for surface_bias above.
        if (!chunk.surface_bias && chunk.render_phase != WorldRenderPhase::Spline) h.flags |= RI::kHotFrustum;
        if (!huge_aabb) {
            const std::string& mf = chunk.meta.mesh_file;
            // Never size-culled: terrain tiles, splines/roads/decals (long + flat), path rails and every
            // surface layer. Those are limited ONLY by the visual radius (app side), as before.
            // chunk.no_size_cull: BeamNG TSStatic / forest / ground-cover chunks (set_chunk_no_size_cull).
            const bool size_exempt =
                chunk.is_terrain || chunk.no_size_cull || chunk.fixed_lit || chunk.decal || chunk.surface_bias ||
                chunk.lod_capable ||
                chunk.render_phase == WorldRenderPhase::Terrain || chunk.render_phase == WorldRenderPhase::Spline ||
                chunk.render_phase == WorldRenderPhase::Surface || chunk.render_phase == WorldRenderPhase::OnSurface ||
                chunk.render_phase == WorldRenderPhase::PreSurface || mf == "__oo_terrain__" ||
                mf == "__terrain_tile__" || mf == "__spline__" || mf == "__spline_merged__";
            if (!size_exempt) h.flags |= RI::kHotSize;
        }
        h.mn[0] = wminx, h.mn[1] = wminy, h.mn[2] = wminz;
        h.mx[0] = wmaxx, h.mx[1] = wmaxy, h.mx[2] = wmaxz;
        // a wall for the occlusion picture: a building's size, solid (not a vehicle, a plant, a sign on another)
        if (!(h.flags & RI::kHotNoHide) && !chunk.wind_sway && !chunk.split_blend && !chunk.decal && !chunk.opaque_batches.empty() &&
            (chunk.render_phase == WorldRenderPhase::Normal || chunk.render_phase == WorldRenderPhase::Surface)) {
            const float a = wmaxx - wminx, b = wmaxy - wminy, c = wmaxz - wminz;
            const float top = (std::max)(a, (std::max)(b, c)), low = (std::min)(a, (std::min)(b, c));
            const std::string& mf = chunk.meta.mesh_file;
            if (top >= 5.f && a + b + c - top - low >= 3.f && mf != "__spline__" && mf != "__spline_merged__") h.flags |= RI::kHotWall;
        }
        return h;
    };
    const auto hot_in_view = [&](const CullHot& h) -> bool {
        if ((h.flags & RI::kHotAlways) || !have_frustum) return true;
        const float wminx = h.mn[0], wminy = h.mn[1], wminz = h.mn[2];
        const float wmaxx = h.mx[0], wmaxy = h.mx[1], wmaxz = h.mx[2];
        if (d.cull_max_distance > 0.f && (h.flags & RI::kHotDistance)) {
            const float cx = 0.5f * (wminx + wmaxx) - d.camera_world_pos[0];
            const float cy = 0.5f * (wminy + wmaxy) - d.camera_world_pos[1];
            const float cz = 0.5f * (wminz + wmaxz) - d.camera_world_pos[2];
            const float ex = wmaxx - wminx, ey = wmaxy - wminy, ez = wmaxz - wminz;
            const float r2 = 0.25f * (ex * ex + ey * ey + ez * ez);
            const float lim = d.cull_max_distance * 1.1f + std::sqrt(r2) + 10.f; // margin: no edge popping
            if (cx * cx + cy * cy + cz * cz > lim * lim) return false;
        }
        if (h.flags & RI::kHotFrustum) {
            // Margin around the box: edges of objects popped out at the screen border (bbox from the
            // rest pose, animated parts / thin overhangs outside it, cached AABB of a moved chunk).
            const float ext = (std::max)({wmaxx - wminx, wmaxy - wminy, wmaxz - wminz});
            const float m = (std::min)(2.f + 0.15f * ext, 30.f);
            if (!omsi::aabb_in_frustum(cull_frustum, wminx - m, wminy - m, wminz - m, wmaxx + m, wmaxy + m,
                                       wmaxz + m))
                return false;
        }
        if (size_k2 > 0.f && (h.flags & RI::kHotSize)) {
            {
                const float ex = wmaxx - wminx, ey = wmaxy - wminy, ez = wmaxz - wminz;
                const float r2 = 0.25f * (ex * ex + ey * ey + ez * ez); // bounding-sphere radius^2
                const float cx = 0.5f * (wminx + wmaxx) - d.camera_world_pos[0];
                const float cy = 0.5f * (wminy + wmaxy) - d.camera_world_pos[1];
                const float cz = 0.5f * (wminz + wmaxz) - d.camera_world_pos[2];
                const float dist2 = cx * cx + cy * cy + cz * cz;
                const float sm = h.size_scale;
                if (dist2 > r2 && r2 < size_k2 * sm * sm * dist2) {
                    // Sphere says "small". Confirm with the real projected AABB: an object is only hidden when
                    // its LARGEST on-screen extent (height or width) is under the threshold. A long/flat thing
                    // (fence, wall, platform edge) keeps one long dimension and stays visible.
                    bool any_behind = false;
                    float nx0 = 1.e30f, nx1 = -1.e30f, ny0 = 1.e30f, ny1 = -1.e30f;
                    for (int k = 0; k < 8 && !any_behind; ++k) {
                        const DirectX::XMVECTOR clip = DirectX::XMVector4Transform(
                            DirectX::XMVectorSet((k & 1) ? wmaxx : wminx, (k & 2) ? wmaxy : wminy,
                                                 (k & 4) ? wmaxz : wminz, 1.f),
                            size_vp);
                        const float w = DirectX::XMVectorGetW(clip);
                        if (w <= 1.e-3f) {
                            any_behind = true;
                            break;
                        }
                        const float nx = DirectX::XMVectorGetX(clip) / w;
                        const float ny = DirectX::XMVectorGetY(clip) / w;
                        nx0 = (std::min)(nx0, nx);
                        nx1 = (std::max)(nx1, nx);
                        ny0 = (std::min)(ny0, ny);
                        ny1 = (std::max)(ny1, ny);
                    }
                    if (!any_behind) {
                        const float ext_h = (ny1 - ny0) * 0.5f;                  // fraction of screen height
                        const float ext_w = (nx1 - nx0) * 0.5f * size_aspect;     // same unit, from width
                        if ((std::max)(ext_h, ext_w) < size_frac * 0.6f * sm) return false; // margin
                    }
                    // behind/straddling the camera plane: keep (cannot be judged safely)
                }
            }
        }
        return true;
    };

    // Auto-instancing support: clone_chunk already shares VB/IB (same GPU buffers, unique
    // world matrix + chunk index for picks/IDs). Below we (1) skip redundant VB/IB binds when
    // consecutive draws share the same buffers, and (2) optionally sort opaque draws by
    // shared mesh pointer so clones of the same .o3d cluster together â†’ fewer state changes.
    // Object/spline map IDs are untouched; we never merge logical instances into one mesh.
    // (VB/IB keyed by GPU address, not by resource: meshes share the 64 MB arenas of VbArenaPool)
    struct DrawBindCache {
        D3D12_GPU_VIRTUAL_ADDRESS vb = 0;
        D3D12_GPU_VIRTUAL_ADDRESS ib = 0;
        ID3D12PipelineState* pso = nullptr;
        D3D12_GPU_DESCRIPTOR_HANDLE srv{};
        bool srv_valid = false;
        std::uint32_t draws = 0;
        std::uint32_t vb_binds = 0;
    };
    // Where the draw lambdas record: the frame's list, or (parallel opaque pass) a worker's own list and bind
    // cache (thread_local: the job pool runs the parts on any thread, the caller included).
    struct RecCtx {
        ID3D12GraphicsCommandList* cl = nullptr;
        DrawBindCache bc{};
    };
    RecCtx main_rc{fr.command_list.Get(), {}};
    static thread_local RecCtx* t_rc = nullptr;
    t_rc = &main_rc;
    DrawBindCache& bind_cache = main_rc.bc;
    std::uint32_t worker_draws = 0, worker_vb_binds = 0;

    auto is_terrain_chunk = [](const GpuMeshChunk& chunk) {
        if (chunk.is_terrain) return true; // editor/BeamNG terrain tiles (set_chunk_terrain)
        const auto& fn = chunk.meta.mesh_file;
        return fn == "__terrain_tile__" || fn == "__oo_terrain__";
    };

    // BeamNG doubleSided: swap in the CULL_NONE variant of the PSO the phase/alpha logic picked.
    // content meshes (.o3d / .x): Direct3D culls their back faces and models rely on it (glass and decals
    // are modelled once per side) - openOMSI culls_back_faces. Vegetation / double-sided keep both sides.
    auto cull_content = [&](ID3D12PipelineState* pso, const GpuMeshChunk& ch, const MaterialDrawBatch& batch,
                            bool special_pass) -> ID3D12PipelineState* {
        // (text planes keep both sides: a sign read from behind beats a blank sign; the editor shows them
        //  from any side while placing)
        if (special_pass || batch.double_sided || ch.wind_sway || batch.is_text_texture) return pso;
        if (ch.content_mesh < 0) {
            const auto& mf = ch.meta.mesh_file;
            auto ends_ci = [&](const char* suf, std::size_t n) {
                if (mf.size() < n) return false;
                for (std::size_t k = 0; k < n; ++k)
                    if (std::tolower(static_cast<unsigned char>(mf[mf.size() - n + k])) != suf[k]) return false;
                return true;
            };
            ch.content_mesh = (ends_ci(".o3d", 4) || ends_ci(".x", 2) || ends_ci(".bof", 4)) ? 1 : 0;
        }
        if (ch.content_mesh == 0) return pso;
        if (pso == d.pipeline_state_alpha.Get() && d.pipeline_state_alpha_cull) return d.pipeline_state_alpha_cull.Get();
        if (pso == d.pipeline_state_alpha_nozwrite.Get() && d.pipeline_state_alpha_nozwrite_cull)
            return d.pipeline_state_alpha_nozwrite_cull.Get();
        if (pso == d.pipeline_state_alpha_decal.Get() && d.pipeline_state_alpha_decal_cull)
            return d.pipeline_state_alpha_decal_cull.Get();
        if (pso == d.pipeline_state_surface_bias.Get() && d.pipeline_state_surface_bias_cull)
            return d.pipeline_state_surface_bias_cull.Get();
        if (pso == d.pipeline_state_ghost_surface.Get() && d.pipeline_state_ghost_surface_cull)
            return d.pipeline_state_ghost_surface_cull.Get();
        if (pso == d.pipeline_state_on_surface.Get() && d.pipeline_state_on_surface_cull)
            return d.pipeline_state_on_surface_cull.Get();
        return pso;
    };
    auto apply_double_sided = [&](ID3D12PipelineState* pso, const MaterialDrawBatch& batch) {
        if (!batch.double_sided) return pso;
        if (pso == d.pipeline_state.Get() && d.pipeline_state_double_sided)
            return d.pipeline_state_double_sided.Get();
        if (d.pipeline_state_double_sided_cutout && pso == d.pipeline_state_veg_cutout.Get())
            return d.pipeline_state_double_sided_cutout.Get();
        return pso; // alpha/blend/surface PSOs already use CULL_NONE
    };

    // Ground layers (roads / .sli = 1, [surface] objects = 2). Their [matl_alpha] 2 materials are drawn in
    // two parts: the opaque CORE (texels with a >= 0.98) in the opaque phase with the ground PSO, WRITING
    // DEPTH - so between overlapping roads, sidewalks and markings the triangle that is really higher at
    // that pixel wins, vertex by vertex, whatever the draw order - then the translucent REMAINDER (a < 0.98)
    // blended over that true depth. (Omsi.exe keeps z-write on for alpha 2 unless [matl_noZwrite]; drawing
    // the whole material blended WITHOUT depth made the order decide: a flat road drawn after a sidewalk
    // covered the sidewalk although every vertex of the road is lower.)
    auto ground_kind = [&](const GpuMeshChunk& c) -> int {
        if (c.render_phase == WorldRenderPhase::Spline || c.meta.mesh_file == "__spline_merged__" ||
            c.meta.mesh_file == "__spline__")
            return 1;
        if (c.surface_bias || c.render_phase == WorldRenderPhase::Surface) return 2;
        return 0;
    };
    static const bool s_ground_split = std::getenv("OMSI_NO_GROUND_SPLIT") == nullptr; // (A/B test switch)
    // (each recording thread has its own: the alpha phase is recorded while another thread is still at the opaque pass)
    static thread_local bool ground_core_pass, vehicle_core_pass, ground_split_active, tree_core_pass, tree_rest;
    ground_core_pass = false;    // drawing only the opaque cores of ground alpha-2 batches
    vehicle_core_pass = false;   // the same for vehicles' alpha-2 batches (split_blend chunks)
    ground_split_active = false; // the cores were drawn: the alpha phase draws only the remainders
    tree_core_pass = false;      // drawing only the solid texels of flat trees (see the alpha phase)
    tree_rest = false;           // the chunk being drawn has had its solid texels drawn: only the others
    // surface alpha phase: 1 = leave out the depth-written [matl_alpha] 2 batches (drawn after, in file order),
    // 2 = only those; the alpha-test parts of the same chunks stay instanced
    static thread_local int blend_filter;
    blend_filter = 0;
    // [PERF] The depth-only twin of the PSO a batch is drawn with, or null when the batch is left out of the
    // prepass (it may discard texels, writes no depth, or moves in the wind). See pipeline.cpp pipeline_state_zpre.
    auto z_prepass_pso = [&](ID3D12PipelineState* pso, const GpuMeshChunk& c,
                             const MaterialDrawBatch& b) -> ID3D12PipelineState* {
        if (b.alpha_mode != MatlAlphaMode::opaque || c.wind_sway || d.bus_touch(c) != 0) return nullptr;
        if (pso == d.pipeline_state.Get()) return d.pipeline_state_zpre[0].Get();
        if (pso == d.pipeline_state_double_sided.Get()) return d.pipeline_state_zpre[1].Get();
        if (pso == d.pipeline_state_surface_bias.Get()) return d.pipeline_state_zpre[2].Get();
        if (pso == d.pipeline_state_surface_bias_cull.Get()) return d.pipeline_state_zpre[3].Get();
        if (pso == d.pipeline_state_spline_bias.Get()) return d.pipeline_state_zpre[4].Get();
        return nullptr;
    };
    // The short pixel shaders (see LitePsos) of this frame
    const bool simple_now = d.lite_simple != nullptr; // (Ajustes > Sombreado simple)
    const HelloO3dRenderer::Impl::LitePsos* const lite_now =
        simple_now ? d.lite_simple.get() : d.lite.get();
    const bool lite_more = d.fps.on(kFpsTwins);
    const bool no_live = !d.env_live(); // (as write_road_mirror_cb told the shaders)
    // Trees near by (gfx.tree_density): their crown with depth in place of the two boards, half its leaves further off
    const auto crown_of = [&](const GpuMeshChunk& c, UINT& count) -> const HelloO3dRenderer::Impl::TreeCrown* {
        if (d.gfx.tree_density < 1 || !c.wind_sway || t_mirror_pass || d.tree_crowns.empty() || !d.pipeline_state_veg_cutout) return nullptr;
        const float dx = c.local_world_transposed._14 - d.camera_world_pos[0];
        const float dy = c.local_world_transposed._24 - d.camera_world_pos[1];
        const float far_m = d.gfx.tree_density > 1 ? 120.f : 70.f, r2 = dx * dx + dy * dy;
        if (r2 > far_m * far_m) return nullptr;
        const auto of = d.tree_crown_of.find(c.vertex_buffer_view.BufferLocation);
        if (of == d.tree_crown_of.end()) return nullptr;
        const auto it = d.tree_crowns.find(of->second);
        if (it == d.tree_crowns.end() || !it->second) return nullptr;
        const auto* const k = it->second->other && (static_cast<std::uint32_t>(c.tree_seed) * 2654435761u >> 31) != 0 ? it->second->other.get() : it->second.get();
        count = r2 < 22.f * 22.f ? k->all : r2 < 45.f * 45.f ? k->half : k->few;
        return k;
    };
    // The shape of walls and streets (relief_hlsl.inc) is only drawn within 32 m: farther off a material keeps its
    // short shader. Not in the mirrors' small pictures; vehicles are no walls.
    constexpr float kShapeFlag = -16384.f, kShapeReach = 33.f;
    const bool shapes_now = d.gfx.wall_shapes && !d.gfx.simple_shading && !t_mirror_pass;
    auto shape_near = [&](const GpuMeshChunk& c) -> bool {
        if (c.wind_sway || c.vehicle_mesh || c.vehicle_self || c.interior || c.fixed_lit) return false;
        const float* mn = c.aabb_cache_valid ? c.aabb_cache_min : c.meta.bbox_min;
        const float* mx = c.aabb_cache_valid ? c.aabb_cache_max : c.meta.bbox_max;
        float d2 = 0.f;
        for (int k = 0; k < 3; ++k) {
            const float o = (std::max)({mn[k] - d.camera_world_pos[k], d.camera_world_pos[k] - mx[k], 0.f});
            d2 += o * o;
        }
        return d2 < kShapeReach * kShapeReach;
    };
    auto draw_chunk_batches = [&](const GpuMeshChunk& chunk, const std::vector<MaterialDrawBatch>& batches,
                                  bool shadow_pass, bool invert_pass = false, bool wireframe_pass = false,
                                  bool detail_pass = false) {
        if (batches.empty()) return;
        const int chunk_near = shapes_now && !shadow_pass && !invert_pass && !wireframe_pass && shape_near(chunk) ? 1 : 0;
        UINT crown_n = 0;
        const bool plain_pass = !shadow_pass && !invert_pass && !wireframe_pass && !detail_pass;
        const auto* const crown = plain_pass ? crown_of(chunk, crown_n) : nullptr;
        const int touch = plain_pass ? d.bus_touch(chunk) : 0; // (the driven bus, see bus_brush_hlsl.inc)
        const HelloO3dRenderer::Impl::TreeCrown* stand_in = crown; // the mesh drawn in place of the chunk's own
        if (!stand_in && touch == 2 && chunk.wind_sway && d.bent_boards) stand_in = d.bent_boards.get(), crown_n = stand_in->all;
        // One CB slot per chunk (not per material) â€” avoids matrix stomping when batch count > ring.
        const std::uint32_t slot = std::atomic_ref<std::uint32_t>(d.scene_cb_slot).fetch_add(1u);
        {
            const std::uint32_t slots_per_frame = kSceneCbSlotCount / kFrameCount;
            const std::uint32_t slot_end = (frame_index_ + 1u) * slots_per_frame;
            d.perf_cb_slots_cap = slots_per_frame;
            if (slot >= slot_end) {
                if ((++d.cb_overflow_frames % 120u) == 1u)
                    omsi::log::warn("SCENE_CB_RING_FULL frame=" + std::to_string(frame_index_) +
                                    " cap=" + std::to_string(slots_per_frame) +
                                    " draws=" + std::to_string(d.perf_draws) +
                                    " -> draws skipped; raise kSceneCbSlotCount");
                return;
            }
        }
        d.perf_cb_slots_used = slot - frame_index_ * (kSceneCbSlotCount / kFrameCount) + 1u;
        // (built here and only WRITTEN to the upload ring: the ring is write-combined memory - reading it back for
        // the instance copy below cost an uncached round trip on every draw).
        const DirectX::XMFLOAT4X4 own_world = crown && d.gfx.tree_shapes ? tree_own_shape(chunk) : chunk.local_world_transposed;
        const DirectX::XMFLOAT4X4 wvp_local = chunk_wvp(d, chunk, &own_world);
        // (root CBV 0 is not written or bound: no shader reads gWorldViewProj, the matrices come from root SRV 3)

        // clone_chunk shares VB/IB: only rebind when the underlying resource changes.
        {
            // detail_pass: the terrain tile's cut mesh (its own VB/IB, never LOD'd).
            const D3D12_GPU_VIRTUAL_ADDRESS vb_ptr =
                stand_in ? stand_in->mesh.vertex_buffer_view.BufferLocation
                : detail_pass ? chunk.detail_vbv.BufferLocation : chunk.vertex_buffer_view.BufferLocation;
            const bool use_lod =
                !stand_in && !detail_pass && chunk.lod_level > 0 && chunk.lod_ib[chunk.lod_level - 1].buffer;
            const D3D12_GPU_VIRTUAL_ADDRESS ib_ptr = stand_in ? stand_in->mesh.index_buffer_view.BufferLocation
                                                     : detail_pass ? chunk.detail_ibv.BufferLocation
                                                     : use_lod   ? chunk.lod_ib[chunk.lod_level - 1].view.BufferLocation
                                                                 : chunk.index_buffer_view.BufferLocation;
            if (t_rc->bc.vb != vb_ptr || t_rc->bc.ib != ib_ptr) {
                t_rc->cl->IASetVertexBuffers(0, 1, stand_in ? &stand_in->mesh.vertex_buffer_view : detail_pass ? &chunk.detail_vbv : &chunk.vertex_buffer_view);
                t_rc->cl->IASetIndexBuffer(stand_in ? &stand_in->mesh.index_buffer_view : detail_pass ? &chunk.detail_ibv
                                                  : use_lod   ? &chunk.lod_ib[chunk.lod_level - 1].view
                                                              : &chunk.index_buffer_view);
                t_rc->bc.vb = vb_ptr;
                t_rc->bc.ib = ib_ptr;
                ++t_rc->bc.vb_binds;
            }
            ++t_rc->bc.draws;
        }
        // v22.09.34 unified: write WVP into StructuredBuffer + bind SRV root[3]
        // (same as .17 â€” without this, VS reads zeros â†’ nothing on screen).
        if (!d.instance_buffer || !d.instance_buffer_cpu) {
            omsi::log::error("instance_buffer not created â€” geometry will be invisible");
        } else {
            const std::uint32_t base = frame_index_ * HelloO3dRenderer::Impl::kMaxInstancesPerDraw;
            // Lower half for color; upper half reserved for CSM casters when shadows on.
            const std::uint32_t inst_cap = (d.csm_ready && d.sun_shadow_enable > 0.5f)
                                              ? (HelloO3dRenderer::Impl::kMaxInstancesPerDraw / 2)
                                              : HelloO3dRenderer::Impl::kMaxInstancesPerDraw;
            d.perf_instance_cap = inst_cap;
            // NEVER wrap mid-frame â€” that overwrites WVP of draws already recorded â†’ ghosts / scale jump.
            const std::uint32_t cur_i = std::atomic_ref<std::uint32_t>(d.instance_write_cursor).fetch_add(1u);
            if (cur_i < inst_cap) {
                const std::uint32_t inst_slot = base + cur_i;
                auto* dst = reinterpret_cast<HelloO3dRenderer::Impl::InstanceMatrices*>(
                    d.instance_buffer_cpu + inst_slot * HelloO3dRenderer::Impl::kInstanceStride);
                dst->wvp = wvp_local;
                dst->world = own_world;
                const D3D12_GPU_VIRTUAL_ADDRESS inst_gpu =
                    d.instance_buffer->GetGPUVirtualAddress() +
                    static_cast<UINT64>(inst_slot) * HelloO3dRenderer::Impl::kInstanceStride;
                t_rc->cl->SetGraphicsRootShaderResourceView(3, inst_gpu);
            } else {
                // Overflow: SKIP this draw instead of reusing the last bound matrix.
                // Reusing it drew many objects at one position/scale (huge / shifted / not
                // clickable). Skipping only omits an object for this frame â€” never corrupts others.
                ++d.perf_instance_overflow;
                static std::uint32_t s_ovf = 0;
                if ((++s_ovf % 120u) == 1u)
                    omsi::log::warn("INSTANCE_RING_OVERFLOW frame=" + std::to_string(frame_index_) +
                                    " cap=" + std::to_string(inst_cap) +
                                    " shadows=" + (d.csm_ready && d.sun_shadow_enable > 0.5f ? "on" : "off") +
                                    " cursor=" + std::to_string(d.instance_write_cursor) +
                                    " draws=" + std::to_string(d.perf_draws) +
                                    " -> draw skipped (no corruption). Raise kMaxInstancesPerDraw.");
                return;
            }
        }

        // Per-chunk string compares hoisted out of the per-batch loop (100-material meshes paid them 100x).
        const bool chunk_is_terrain = is_terrain_chunk(chunk);
        const bool chunk_is_spline_merged = chunk.meta.mesh_file == "__spline_merged__";
        const bool chunk_is_spline_name = chunk.meta.mesh_file == "__spline__";
        const int chunk_ground = ground_kind(chunk);
        // Depth prepass: batches one after the other in the index buffer, same pipeline = one draw (materials do
        // not matter there; same triangles, same order). FEDITOR_NO_ZPRE_MERGE=1: a draw for each
        static const bool s_zpre_merge = std::getenv("FEDITOR_NO_ZPRE_MERGE") == nullptr;
        UINT zp_start = 0, zp_count = 0;
        const auto zp_flush = [&]() {
            if (zp_count > 0) t_rc->cl->DrawIndexedInstanced(zp_count, 1, zp_start, 0, 0);
            zp_count = 0;
        };
        for (const auto& batch : batches) {
            if (batch.index_count == 0) continue;
            if (t_mirror_pass && batch.mirror_index >= 0) continue; // (a mirror does not show mirrors)
            if (blend_filter != 0 && chunk_ground == 0 &&
                ((batch.alpha_mode == MatlAlphaMode::alpha_blend) != (blend_filter == 2)))
                continue;

            ID3D12PipelineState* pso = d.pipeline_state.Get();
            const bool ghost_opacity = chunk.opacity < 0.995f;
            const bool ground_split = chunk_ground != 0 && batch.alpha_mode == MatlAlphaMode::alpha_blend &&
                                      !batch.no_zwrite && !batch.no_zcheck && !batch.is_on_surface &&
                                      !batch.is_shadow && !batch.is_text_texture && !chunk.decal &&
                                      !ghost_opacity && !shadow_pass && !wireframe_pass && !invert_pass &&
                                      !detail_pass && s_ground_split && d.pipeline_state_spline_bias && d.pipeline_state_surface_bias;
            if (ground_core_pass && !ground_split) continue;
            const bool veh_split = chunk.split_blend && batch.alpha_mode == MatlAlphaMode::alpha_blend &&
                                   !batch.is_text_texture && !batch.is_shadow && !ghost_opacity && !shadow_pass &&
                                   !wireframe_pass && !invert_pass && !detail_pass;
            if (vehicle_core_pass && !veh_split) continue;
            float alpha_mode_override = -1.f;
            bool fade_pso = false; // (both faces, as the prepass drew them: no culling variant)
            if (detail_pass && d.pipeline_state_terrain_bias) {
                pso = d.pipeline_state_terrain_bias.Get();
            } else if (chunk.detail_ready && chunk.detail_active && !wireframe_pass && !invert_pass && !shadow_pass &&
                       d.pipeline_state_terrain_underlay) {
                pso = d.pipeline_state_terrain_underlay.Get(); // uncut base mesh behind the cut detail
            } else if (chunk_is_terrain && d.pipeline_state_terrain_bias) {
                pso = d.pipeline_state_terrain_bias.Get();
            } else if (chunk.screen_space && d.pipeline_state_alpha_nozcheck) {
                pso = d.pipeline_state_alpha_nozcheck.Get();
            } else if (wireframe_pass) {
                pso = d.pipeline_state_wireframe.Get();
            } else if (invert_pass) {
                pso = d.pipeline_state_invert.Get();
            } else if (shadow_pass || batch.is_shadow) {
                pso = d.pipeline_state_alpha_shadow.Get();
            } else if (ghost_opacity && !chunk_is_terrain) {
                // Editor opacity slider: checked before the spline / surface / on_surface pipelines,
                // which ignored it (splines and [surface] .sco stayed opaque). Blend, depth test, no
                // depth write; ground layers keep their pull over the terrain.
                const bool ground = chunk.render_phase == WorldRenderPhase::Spline || chunk_is_spline_merged ||
                                    chunk_is_spline_name || chunk.surface_bias ||
                                    chunk.render_phase == WorldRenderPhase::Surface ||
                                    chunk.render_phase == WorldRenderPhase::OnSurface || batch.is_on_surface ||
                                    chunk.decal;
                if (t_fade_pass != 0 && d.pipeline_state_fade_depth[0]) {
                    // the fade: depth of the nearest ghost surface first, then only that surface's colour - a
                    // concrete platform behind a ghosted bus no longer drew over the bus's lower half because it
                    // came later in the order
                    pso = (t_fade_pass == 1 ? d.pipeline_state_fade_depth : d.pipeline_state_fade_color)[ground ? 1 : 0].Get();
                    fade_pso = true;
                } else {
                    pso = (ground && d.pipeline_state_ghost_surface) ? d.pipeline_state_ghost_surface.Get()
                                                                     : d.pipeline_state_alpha_nozwrite.Get();
                }
            } else if (batch.alpha_mode == MatlAlphaMode::alpha_blend && d.pipeline_state_ghost_surface &&
                       (chunk.render_phase == WorldRenderPhase::Spline || chunk_is_spline_merged ||
                        chunk_is_spline_name || chunk.surface_bias ||
                        chunk.render_phase == WorldRenderPhase::Surface)) {
                // [matl_alpha] 2 on roads / [surface] objects: core (opaque texels, depth written) in the
                // opaque phase, the translucent remainder here (see ground_kind above)
                if (ground_core_pass) {
                    pso = chunk_ground == 1 ? d.pipeline_state_spline_bias.Get() : d.pipeline_state_surface_bias.Get();
                    alpha_mode_override = 3.f; // ps: keep a >= 0.98 only
                } else if (ground_split && ground_split_active) {
                    pso = (chunk_ground == 1 && d.pipeline_state_ghost_spline) ? d.pipeline_state_ghost_spline.Get()
                                                                               : d.pipeline_state_ghost_surface.Get();
                    alpha_mode_override = 2.2f; // ps_alpha: drop the texels the core already drew
                } else {
                    pso = d.pipeline_state_ghost_surface.Get();
                }
            } else if (batch.is_on_surface || chunk.decal ||
                       chunk.render_phase == WorldRenderPhase::OnSurface) {
                pso = d.pipeline_state_on_surface ? d.pipeline_state_on_surface.Get()
                                                  : d.pipeline_state_alpha_nozwrite.Get();
            } else if ((chunk.render_phase == WorldRenderPhase::Spline || chunk_is_spline_merged ||
                        chunk_is_spline_name) &&
                       d.pipeline_state_spline_bias) {
                // every road the same pull (openOMSI code 1.0), merged or single: a single spline on the
                // surface pull came through the merged roads it overlaps
                // Road/spline surfaces: depth-biased over terrain, but back-face culled (top only).
                pso = d.pipeline_state_spline_bias.Get();
            } else if ((chunk.surface_bias || chunk.render_phase == WorldRenderPhase::Surface) &&
                       d.pipeline_state_surface_bias) {
                pso = d.pipeline_state_surface_bias.Get();
            } else if (chunk.path_rail && d.pipeline_state_path_rail && !ghost_opacity) {
                pso = d.pipeline_state_path_rail.Get(); // over the ground, own height (see vs_rail)
            } else if (batch.is_text_texture && d.pipeline_state_ghost_surface && !ghost_opacity) {
                pso = d.pipeline_state_text_cull ? d.pipeline_state_text_cull.Get()
                      : d.pipeline_state_ghost_surface_cull ? d.pipeline_state_ghost_surface_cull.Get()
                                                            : d.pipeline_state_ghost_surface.Get(); // text over its board, one-sided as Omsi.exe draws it (see mesh.cpp)
            } else if (batch.alpha_mode == MatlAlphaMode::alpha_blend || ghost_opacity) {
                // [matl_alpha] 2 or editor opacity < 1: SRC_ALPHA blend.
                // Ghost uses nozwrite so semi-transparent meshes don't occlude each other wrongly.
                if (batch.is_presurface && d.pipeline_state_presurface_alpha && !ghost_opacity)
                    pso = d.pipeline_state_presurface_alpha.Get();
                else if (batch.no_zcheck)
                    pso = d.pipeline_state_alpha_decal.Get();
                else if (batch.no_zwrite || ghost_opacity)
                    pso = d.pipeline_state_alpha_nozwrite.Get();
                else if (veg_cutout_enabled() && d.pipeline_state_veg_cutout && batch.has_texture &&
                         !batch.is_text_texture)
                    pso = d.pipeline_state_veg_cutout.Get(); // cutout: no blend, writes depth
                else
                    pso = d.pipeline_state_alpha.Get();
            } else if (batch.alpha_mode == MatlAlphaMode::alpha_test) {
                // [matl_alpha] 1: 1-bit punch, no blend (opaque PSO + discard in shader).
                pso = d.pipeline_state.Get();
            }
            if (vehicle_core_pass) {
                pso = d.pipeline_state.Get(); // solid, depth written (CULL_NONE for a double-sided batch below)
                alpha_mode_override = 3.f;
            } else if (veh_split) {
                alpha_mode_override = 2.2f; // only the translucent texels (the core is drawn)
            }
            if (tree_core_pass || tree_rest) {
                const bool splits = pso == d.pipeline_state_alpha.Get() && batch.has_texture && batch.alpha_scale > 0.995f;
                if (tree_core_pass && !splits) continue;
                if (tree_core_pass) pso = d.pipeline_state_double_sided.Get();
                if (splits) alpha_mode_override = tree_core_pass ? 3.f : 2.2f;
            }
            if (!fade_pso) {
                pso = cull_content(pso, chunk, batch, wireframe_pass || invert_pass || shadow_pass);
                pso = apply_double_sided(pso, batch);
                if (crown) pso = d.pipeline_state_veg_cutout.Get(); // (a leaf shows both its sides)
            }
            if (t_z_prepass) {
                ID3D12PipelineState* const zp = z_prepass_pso(pso, chunk, batch);
                if (!zp) continue;
                if (t_rc->bc.pso != zp) {
                    zp_flush(); // (the waiting range belongs to the pipeline before)
                    t_rc->cl->SetPipelineState(zp);
                    t_rc->bc.pso = zp;
                }
                if (chunk.lod_level > 0 && chunk.lod_ib[chunk.lod_level - 1].buffer) {
                    if (batch.index_start == 0)
                        t_rc->cl->DrawIndexedInstanced(chunk.lod_ib[chunk.lod_level - 1].index_count, 1, 0, 0, 0);
                    else
                        t_rc->cl->DrawIndexedInstanced(batch.index_count, 1, batch.index_start, 0, 0);
                } else if (s_zpre_merge && zp_count > 0 && batch.index_start == zp_start + zp_count) {
                    zp_count += batch.index_count;
                } else {
                    zp_flush();
                    zp_start = batch.index_start;
                    zp_count = batch.index_count;
                }
                continue;
            }
            float material_mode =
                wireframe_pass ? 3.f
                               : (invert_pass ? 2.f
                                              : ((shadow_pass || batch.is_shadow)
                                                     ? 1.f
                                                     : (chunk.fixed_lit ? 4.f : 0.f)));
            const bool pbr_draw = batch.pbr && material_mode == 0.f;
            if (pbr_draw) material_mode = 5.f;
            // a mirror mesh with its picture: shown as drawn (unlit - shaded again by the glass's own normal,
            // which faces backwards, the mirrors went black: openOMSI's note)
            const int mi = batch.mirror_index;
            const bool mirror_tex = !t_mirror_pass && mi >= 0 && mi < HelloO3dRenderer::Impl::kEnvRt &&
                                    d.mirrors[mi].ready && d.mirrors[mi].drawn && material_mode == 0.f;
            if (mirror_tex) material_mode = 4.f;
            const bool film = batch.rain_film && material_mode == 0.f && batch.alpha_mode == MatlAlphaMode::alpha_blend;
            if (film && (vehicle_core_pass || (chunk.opacity * batch.alpha_scale < 0.008f && !(chunk.vehicle_self && d.window_weather.mist > 0.5f))))
                continue; // (a dry, clear pane)
            if (batch.has_envmap && !t_mirror_pass && d.gfx.live_reflections && d.gfx.fixed_reflections)
                std::atomic_ref<std::uint32_t>(d.env_seen).store(1u, std::memory_order_relaxed);
            const float env_strength =
                mirror_tex ? 0.f : (pbr_draw ? batch.pbr_detail_scale : (batch.has_envmap && d.gfx.fixed_reflections ? batch.envmap_strength : 0.f));
            const float alpha_mode_f = alpha_mode_override >= 0.f ? alpha_mode_override
                                                                  : static_cast<float>(static_cast<int>(batch.alpha_mode));
            // (its table with the material maps, if the texture has any)
            const SurfaceMaps::Bind* const maps =
                material_mode == 0.f && !batch.pbr && batch.has_texture && !batch.is_text_texture && !chunk.wind_sway
                    ? d.surf.find(batch.srv_gpu, d.srv_heap_gpu, d.srv_stride)
                    : nullptr;
            const bool shape = chunk_near == 1 && material_mode == 0.f && !pbr_draw && batch.has_texture && !batch.is_text_texture && alpha_mode_f < 0.5f;
            if (shape) d.surf.wants(batch.srv_gpu, d.srv_heap_gpu, d.srv_stride);
            const float point_sample = pbr_draw ? batch.pbr_flags : maps ? (maps->shape ? (shape ? kShapeFlag : 0.f) : maps->flags) : (batch.is_text_texture ? 1.f : 0.f);
            if (chunk.wind_sway) d.frame_drew_sway = true;
            float obj_consts[16];
            pack_env_object(obj_consts, env_strength, material_mode, chunk.highlight, chunk.highlight_r,
                            chunk.highlight_g, chunk.highlight_b, batch.uv_off_x, batch.uv_off_y,
                            alpha_mode_f, point_sample, chunk.opacity * batch.alpha_scale, d.ambient_scale,
                            static_cast<float>(d.scene_light_count), batch.alpha_ref,
                            (batch.pbr_opacity_map ? 1.f : 0.f) + (batch.pbr_tint_rgb ? 2.f : 0.f) + (chunk.wind_sway ? 8.f : 0.f) + (crown ? 64.f : 0.f) + d.relief_flag(batch, chunk.wind_sway) + ((!pbr_draw && batch.has_nightmap) ? 4.f : 0.f) + ((!pbr_draw && batch.has_nightmap && batch.lightmap_mode) ? 16.f : 0.f) + chunk.env_bits(batch) + ((!pbr_draw && batch.has_nightmap && batch.night_always) ? 65536.f : 0.f) + (maps && maps->rooms && batch.has_nightmap && !batch.lightmap_mode && !batch.night_always && !chunk.wind_sway && !chunk.vehicle_mesh && !chunk.vehicle_self && !chunk.interior ? 128.f : 0.f) + (chunk.interior ? 131072.f : 0.f) + (chunk.vehicle_self ? 262144.f : 0.f) + (batch.wet_ok ? 524288.f : 0.f) + ((!pbr_draw && batch.has_nightmap && batch.lightmap_mode && batch.lightmap_scale >= 0.f) ? 64.f * (1.f + std::round(std::clamp(batch.lightmap_scale, 0.f, 1.f) * 255.f)) : 0.f), pbr_draw ? batch.pbr_detail_distance : batch.emissive_packed);
            if (film) {
                pack_window_weather(d, obj_consts, chunk.vehicle_self, t_mirror_pass);
                if (pso == d.pipeline_state_alpha.Get()) pso = d.pipeline_state_alpha_nozwrite.Get(); // (water on glass hides nothing)
                else if (pso == d.pipeline_state_alpha_cull.Get()) pso = d.pipeline_state_alpha_nozwrite_cull.Get();
            }
            ID3D12PipelineState* const by_bus = touch != 0 && !film ? d.bus_twins->pick(pso, touch == 2) : nullptr;
            if (by_bus) pso = by_bus;
            else if (lite_now) pso = lite_now->pick(pso, obj_consts, d.rain_wetness, lite_more, no_live);
            if (t_rc->bc.pso != pso) {
                t_rc->cl->SetPipelineState(pso);
                t_rc->bc.pso = pso;
            }
            t_rc->cl->SetGraphicsRoot32BitConstants(2, 16, obj_consts, 0);

            if (mirror_tex) t_rc->cl->SetGraphicsRootDescriptorTable(1, d.mirrors[mi].srv_gpu);
            else if (batch.has_texture) t_rc->cl->SetGraphicsRootDescriptorTable(1, maps ? maps->table : batch.srv_gpu);
            else t_rc->cl->SetGraphicsRootDescriptorTable(1, d.srv_heap_gpu);
            auto issue = [&]() {
                if (stand_in)
                    t_rc->cl->DrawIndexedInstanced(crown_n, 1, 0, 0, 0);
                else if (!detail_pass && chunk.lod_level > 0 && chunk.lod_ib[chunk.lod_level - 1].buffer &&
                    batch.index_start == 0)
                    t_rc->cl->DrawIndexedInstanced(chunk.lod_ib[chunk.lod_level - 1].index_count, 1, 0, 0, 0);
                else
                    t_rc->cl->DrawIndexedInstanced(batch.index_count, 1, batch.index_start, 0, 0);
            };
            issue();
        }
        zp_flush();
    };

    auto draw_invert_chunk = [&](const GpuMeshChunk& chunk) {
        if (!chunk.opaque_batches.empty()) draw_chunk_batches(chunk, chunk.opaque_batches, false, true);
        if (!chunk.alpha_batches.empty()) draw_chunk_batches(chunk, chunk.alpha_batches, false, true);
    };

    // P6: real GPU instancing for consecutive clones sharing VB/IB (trees, repeated SCOs).
    // Writes N float4x4 into the instance ring and issues one DrawIndexedInstanced.
    auto draw_list_instanced = [&](const std::vector<std::size_t>& indices,
                                   auto batch_getter, bool shadow_pass = false, bool invert_pass = false,
                                   bool wireframe_pass = false) {
        if (indices.empty()) return;
        // Instanced draws take root constants (highlight/opacity) from the group head only.
        UINT crown_any = 0;
        auto per_chunk_state = [&](const GpuMeshChunk& c) {
            return c.highlight > 0.001f || c.opacity < 0.995f || ground_kind(c) != 0 || c.split_blend || (c.wind_sway && crown_of(c, crown_any)) || d.bus_touch(c) != 0;
        };
        std::size_t i = 0;
        while (i < indices.size()) {
            const auto& head = d.mesh_chunks[indices[i]];
            const D3D12_GPU_VIRTUAL_ADDRESS vb = head.vertex_buffer_view.BufferLocation;
            if (per_chunk_state(head)) {
                draw_chunk_batches(head, batch_getter(head), shadow_pass, invert_pass, wireframe_pass);
                ++i;
                continue;
            }
            // An instanced group draws every member with the head's batches: only clones whose batches show the
            // same textures (srv tables) and UV / alpha state may join. Each AI car has its own paint scheme and
            // its own lamp textures ([matl_change] variants): grouped on the vertex buffer alone, every car of a
            // type took the paint and the lamps of whichever clone headed the group - cars changed their skin in
            // front of the camera and never showed their own headlights / blinkers.
            const auto& head_batches = batch_getter(head);
            auto same_look = [&](const GpuMeshChunk& c) {
                if (shadow_pass) return true; // (depth only)
                const auto& cb = batch_getter(c);
                if (cb.size() != head_batches.size()) return false;
                for (std::size_t q = 0; q < cb.size(); ++q) {
                    const auto& a = cb[q];
                    const auto& b = head_batches[q];
                    if (a.srv_gpu.ptr != b.srv_gpu.ptr || a.uv_off_x != b.uv_off_x || a.uv_off_y != b.uv_off_y ||
                        a.alpha_scale != b.alpha_scale || a.alpha_mode != b.alpha_mode || a.double_sided != b.double_sided)
                        return false;
                }
                return true;
            };
            std::size_t j = i + 1;
            while (j < indices.size() && d.mesh_chunks[indices[j]].vertex_buffer_view.BufferLocation == vb &&
                   !per_chunk_state(d.mesh_chunks[indices[j]]) && same_look(d.mesh_chunks[indices[j]]))
                ++j;
            const std::size_t group_n = j - i;
            if (group_n < 2) {
                draw_chunk_batches(head, batch_getter(head), shadow_pass, invert_pass, wireframe_pass);
                i = j;
                continue;
            }
            // Instance all that share this VB (up to kMaxInstancesPerDraw per submit).
            const auto& batches = batch_getter(head);
            if (batches.empty()) {
                i = j;
                continue;
            }
            // Bind VB/IB once
            {
                const D3D12_GPU_VIRTUAL_ADDRESS ib_ptr = head.index_buffer_view.BufferLocation;
                if (t_rc->bc.vb != vb || t_rc->bc.ib != ib_ptr) {
                    t_rc->cl->IASetVertexBuffers(0, 1, &head.vertex_buffer_view);
                    t_rc->cl->IASetIndexBuffer(&head.index_buffer_view);
                    t_rc->bc.vb = vb;
                    t_rc->bc.ib = ib_ptr;
                    ++t_rc->bc.vb_binds;
                }
            }
            const std::uint32_t inst_cap = (d.csm_ready && d.sun_shadow_enable > 0.5f)
                                              ? (HelloO3dRenderer::Impl::kMaxInstancesPerDraw / 2)
                                              : HelloO3dRenderer::Impl::kMaxInstancesPerDraw;
            d.perf_instance_cap = inst_cap;
            std::size_t base_i = i;
            while (base_i < j) {
                const std::size_t n = (std::min)(j - base_i, static_cast<std::size_t>(inst_cap));
                const std::uint32_t region = frame_index_ * HelloO3dRenderer::Impl::kMaxInstancesPerDraw;
                const std::uint32_t got =
                    std::atomic_ref<std::uint32_t>(d.instance_write_cursor).fetch_add(static_cast<std::uint32_t>(n));
                if (got + static_cast<std::uint32_t>(n) > inst_cap) {
                    // Do not spin forever when one VB group exceeds the per-frame
                    // instance ring. Fall back to the normal per-chunk path for the
                    // remainder of this group; correctness is more important than
                    // instancing in this overflow case.
                    for (std::size_t k = base_i; k < j; ++k)
                        draw_chunk_batches(d.mesh_chunks[indices[k]], batch_getter(d.mesh_chunks[indices[k]]),
                                           shadow_pass, invert_pass, wireframe_pass);
                    base_i = j;
                    continue;
                }
                const std::uint32_t inst0 = region + got;
                for (std::size_t k = 0; k < n; ++k) {
                    const auto& ch = d.mesh_chunks[indices[base_i + k]];
                    HelloO3dRenderer::Impl::InstanceMatrices mats{};
                    mats.wvp = chunk_wvp(d, ch);
                    mats.world = ch.local_world_transposed;
                    auto* dst = reinterpret_cast<HelloO3dRenderer::Impl::InstanceMatrices*>(
                        d.instance_buffer_cpu +
                        (inst0 + static_cast<std::uint32_t>(k)) * HelloO3dRenderer::Impl::kInstanceStride);
                    *dst = mats;
                }
                const D3D12_GPU_VIRTUAL_ADDRESS inst_gpu =
                    d.instance_buffer->GetGPUVirtualAddress() +
                    static_cast<UINT64>(inst0) * HelloO3dRenderer::Impl::kInstanceStride;
                t_rc->cl->SetGraphicsRootShaderResourceView(3, inst_gpu);
                bool group_near = false;
                if (shapes_now)
                    for (std::size_t k = 0; k < n && !group_near; ++k) group_near = shape_near(d.mesh_chunks[indices[base_i + k]]);

                // Use first chunk of group for material/env (same prototype for clones).
                const auto& proto = d.mesh_chunks[indices[base_i]];
                for (const auto& batch : batches) {
                    if (batch.index_count == 0) continue;
                    if (blend_filter != 0 && ((batch.alpha_mode == MatlAlphaMode::alpha_blend) != (blend_filter == 2)))
                        continue;
                    ID3D12PipelineState* pso = d.pipeline_state.Get();
                    const bool ghost_opacity = proto.opacity < 0.995f;
                    if (wireframe_pass) pso = d.pipeline_state_wireframe.Get();
                    else if (invert_pass) pso = d.pipeline_state_invert.Get();
                    else if (shadow_pass || batch.is_shadow) pso = d.pipeline_state_alpha_shadow.Get();
                    else if (batch.is_on_surface)
                        pso = d.pipeline_state_on_surface ? d.pipeline_state_on_surface.Get()
                                                         : d.pipeline_state_alpha_nozwrite.Get();
                    else if (batch.alpha_mode == MatlAlphaMode::alpha_blend || ghost_opacity) {
                        if (batch.no_zcheck && !ghost_opacity) pso = d.pipeline_state_alpha_decal.Get(); // (as a chunk drawn alone)
                        else if (batch.no_zwrite) pso = d.pipeline_state_alpha_nozwrite.Get();
                        else if (veg_cutout_enabled() && d.pipeline_state_veg_cutout &&
                                 batch.has_texture && !batch.is_text_texture)
                            pso = d.pipeline_state_veg_cutout.Get(); // cutout: no blend, writes depth
                        else pso = d.pipeline_state_alpha.Get();
                    } else if (batch.alpha_mode == MatlAlphaMode::alpha_test) {
                        pso = d.pipeline_state_alpha.Get();
                    }
                    pso = cull_content(pso, proto, batch, wireframe_pass || invert_pass || shadow_pass);
                    pso = apply_double_sided(pso, batch);
                    if (t_z_prepass) {
                        ID3D12PipelineState* const zp = z_prepass_pso(pso, proto, batch);
                        if (!zp) continue;
                        if (t_rc->bc.pso != zp) {
                            t_rc->cl->SetPipelineState(zp);
                            t_rc->bc.pso = zp;
                        }
                        t_rc->cl->DrawIndexedInstanced(batch.index_count, static_cast<UINT>(n), batch.index_start, 0, 0);
                        ++t_rc->bc.draws;
                        continue;
                    }
                    float material_mode =
                        wireframe_pass ? 3.f
                                       : (invert_pass ? 2.f
                                                      : ((shadow_pass || batch.is_shadow)
                                                             ? 1.f
                                                             : (proto.fixed_lit ? 4.f : 0.f)));
                    const bool pbr_draw = batch.pbr && material_mode == 0.f;
                    if (pbr_draw) material_mode = 5.f;
                    const float env_strength = pbr_draw ? batch.pbr_detail_scale : d.gfx.fixed_reflections ? batch.envmap_strength : 0.f;
                    if (proto.wind_sway) d.frame_drew_sway = true;
                    const SurfaceMaps::Bind* const maps =
                        material_mode == 0.f && !batch.pbr && batch.has_texture && !batch.is_text_texture && !proto.wind_sway
                            ? d.surf.find(batch.srv_gpu, d.srv_heap_gpu, d.srv_stride)
                            : nullptr;
                    const bool shape = group_near && material_mode == 0.f && !pbr_draw && batch.has_texture && !batch.is_text_texture &&
                                       batch.alpha_mode == MatlAlphaMode{};
                    if (shape) d.surf.wants(batch.srv_gpu, d.srv_heap_gpu, d.srv_stride);
                    float obj_consts[16];
                    pack_env_object(obj_consts, env_strength, material_mode, proto.highlight, proto.highlight_r,
                                    proto.highlight_g, proto.highlight_b, batch.uv_off_x, batch.uv_off_y,
                                    static_cast<float>(static_cast<int>(batch.alpha_mode)),
                                    pbr_draw ? batch.pbr_flags : maps ? (maps->shape ? (shape ? kShapeFlag : 0.f) : maps->flags) : (batch.is_text_texture ? 1.f : 0.f), proto.opacity * batch.alpha_scale,
                                    d.ambient_scale, static_cast<float>(d.scene_light_count), batch.alpha_ref,
                                    (batch.pbr_opacity_map ? 1.f : 0.f) + (batch.pbr_tint_rgb ? 2.f : 0.f) + (proto.wind_sway ? 8.f : 0.f) + d.relief_flag(batch, proto.wind_sway) + (batch.wet_ok ? 524288.f : 0.f) + ((!pbr_draw && batch.has_nightmap) ? 4.f : 0.f) + ((!pbr_draw && batch.has_nightmap && batch.lightmap_mode) ? 16.f : 0.f) + proto.env_bits(batch) + ((!pbr_draw && batch.has_nightmap && batch.night_always) ? 65536.f : 0.f) + (maps && maps->rooms && batch.has_nightmap && !batch.lightmap_mode && !batch.night_always && !proto.wind_sway && !proto.vehicle_mesh && !proto.vehicle_self && !proto.interior ? 128.f : 0.f) + (proto.interior ? 131072.f : 0.f) + (proto.vehicle_self ? 262144.f : 0.f) + ((!pbr_draw && batch.has_nightmap && batch.lightmap_mode && batch.lightmap_scale >= 0.f) ? 64.f * (1.f + std::round(std::clamp(batch.lightmap_scale, 0.f, 1.f) * 255.f)) : 0.f), pbr_draw ? batch.pbr_detail_distance : batch.emissive_packed);
                    if (batch.rain_film && material_mode == 0.f && batch.alpha_mode == MatlAlphaMode::alpha_blend)
                        pack_window_weather(d, obj_consts, proto.vehicle_self, t_mirror_pass);
                    if (lite_now) pso = lite_now->pick(pso, obj_consts, d.rain_wetness, lite_more, no_live);
                    if (t_rc->bc.pso != pso) {
                        t_rc->cl->SetPipelineState(pso);
                        t_rc->bc.pso = pso;
                    }
                    t_rc->cl->SetGraphicsRoot32BitConstants(2, 16, obj_consts, 0);
                    if (batch.has_texture) t_rc->cl->SetGraphicsRootDescriptorTable(1, maps ? maps->table : batch.srv_gpu);
                    else t_rc->cl->SetGraphicsRootDescriptorTable(1, d.srv_heap_gpu);
                    t_rc->cl->DrawIndexedInstanced(batch.index_count, static_cast<UINT>(n),
                                                         batch.index_start, 0, 0);
                    ++t_rc->bc.draws;
                    if (n > 1) std::atomic_ref<std::uint64_t>(d.perf_instanced_draws).fetch_add(1u);
                }
                base_i += n;
            }
            i = j;
        }
    };

    // Only [rendertype] presurface (sco priority) draws before terrain â€” not matl.presurface on mesh upload.
    auto skip_presurface = [](const GpuMeshChunk& chunk) {
        return chunk.render_phase == WorldRenderPhase::PreSurface;
    };

    // ---- P3/P4/P5: one frustum pass + tile coarse cull + single VB sort ----
    // Cell size is the active map row (300 m classic, ~380 m WC at Vaals). Origin is
    // editor-space SW of the (0,0) bin â€” set_tile_cull_cell from the editor.
    const float kTileW = d.tile_cull_w > 1.f ? d.tile_cull_w : 300.f;
    const float kTileH = d.tile_cull_h > 1.f ? d.tile_cull_h : 300.f;
    const float kTileOx = d.tile_cull_ox;
    const float kTileOy = d.tile_cull_oy;
    struct TileKey {
        int x = 0, y = 0;
        bool operator==(const TileKey& o) const { return x == o.x && y == o.y; }
    };
    struct TileKeyHash {
        std::size_t operator()(const TileKey& k) const {
            return (static_cast<std::size_t>(k.x) * 73856093u) ^
                   (static_cast<std::size_t>(k.y) * 19349663u);
        }
    };

    // World-space center of chunk AABB (for tile binning).
    auto chunk_world_center = [](const GpuMeshChunk& chunk) -> DirectX::XMFLOAT3 {
        const float mx = 0.5f * (chunk.meta.bbox_min[0] + chunk.meta.bbox_max[0]);
        const float my = 0.5f * (chunk.meta.bbox_min[1] + chunk.meta.bbox_max[1]);
        const float mz = 0.5f * (chunk.meta.bbox_min[2] + chunk.meta.bbox_max[2]);
        const DirectX::XMMATRIX world_t = DirectX::XMLoadFloat4x4(&chunk.local_world_transposed);
        const DirectX::XMMATRIX world = DirectX::XMMatrixTranspose(world_t);
        DirectX::XMVECTOR c = DirectX::XMVector3TransformCoord(
            DirectX::XMVectorSet(mx, my, mz, 1.f), world);
        DirectX::XMFLOAT3 out{};
        DirectX::XMStoreFloat3(&out, c);
        return out;
    };
    auto tile_key_from_world = [&](float wx, float wy) -> TileKey {
        return TileKey{static_cast<int>(std::floor((wx - kTileOx) / kTileW)),
                       static_cast<int>(std::floor((wy - kTileOy) / kTileH))};
    };
    // Frustum test a whole tile as an AABB in world XY (generous Z).
    auto tile_in_frustum = [&](TileKey tk) -> bool {
        if (!have_frustum) return true;
        const float x0 = kTileOx + static_cast<float>(tk.x) * kTileW;
        const float y0 = kTileOy + static_cast<float>(tk.y) * kTileH;
        const float x1 = x0 + kTileW;
        const float y1 = y0 + kTileH;
        const float z0 = -50.f, z1 = 80.f;
        const float pad = 0.15f;
        const float xs[2] = {x0, x1}, ys[2] = {y0, y1}, zs[2] = {z0, z1};
        bool any = false;
        bool all_neg = true, all_pos = true;
        for (int i = 0; i < 2; ++i)
            for (int j = 0; j < 2; ++j)
                for (int k = 0; k < 2; ++k) {
                    DirectX::XMVECTOR p = DirectX::XMVectorSet(xs[i], ys[j], zs[k], 1.f);
                    DirectX::XMVECTOR clip = DirectX::XMVector4Transform(p, cull_wvp);
                    float w = DirectX::XMVectorGetW(clip);
                    if (w < 0.f) all_pos = false;
                    else all_neg = false;
                    float invw = (std::abs(w) > 1.e-6f) ? (1.f / w) : 0.f;
                    float ndc_x = DirectX::XMVectorGetX(clip) * invw;
                    float ndc_y = DirectX::XMVectorGetY(clip) * invw;
                    float ndc_z = DirectX::XMVectorGetZ(clip) * invw;
                    if (ndc_x >= -1.f - pad && ndc_x <= 1.f + pad && ndc_y >= -1.f - pad &&
                        ndc_y <= 1.f + pad && ndc_z >= -pad && ndc_z <= 1.f + pad)
                        any = true;
                }
        if (all_neg) return false;
        return any || !all_pos; // straddling near plane â†’ keep
    };

    // P5: which tiles survive coarse frustum.
    std::unordered_map<TileKey, bool, TileKeyHash> tile_visible;
    tile_visible.reserve(64);
    auto ensure_tile_visible = [&](TileKey tk) -> bool {
        auto it = tile_visible.find(tk);
        if (it != tile_visible.end()) return it->second;
        const bool ok = tile_in_frustum(tk);
        tile_visible.emplace(tk, ok);
        return ok;
    };

    // ---- Terrain tile LOD: pick a level per heavy tile by ring distance to the camera tile -------------
    // ring 0 (tile under the camera) = original mesh, ring 1 = level 2, ring 2 = level 3, ring >= 3 = level 4.
    // Heights (heightfield / object placement) never read this mesh, so lowering it changes only the picture.
    // Replaced buffers (LODs, detail meshes, re-uploaded meshes) freed once the GPU is certainly done with them -
    // every frame: only with terrain LOD on they were never freed otherwise. Signed: an entry queued as "now + 8"
    // looked 2^64 frames old to the unsigned test and went the very next frame.
    ++d.lod_frame_counter;
    for (std::size_t g = 0; g < d.lod_graveyard.size();) {
        if (static_cast<std::int64_t>(d.lod_frame_counter - d.lod_graveyard[g].first) > 8) {
            pool_retire_buffer(std::move(d.lod_graveyard[g].second));
            d.lod_graveyard[g] = std::move(d.lod_graveyard.back());
            d.lod_graveyard.pop_back();
        } else ++g;
    }
    if ((d.lod_frame_counter % 1200u) == 0u) {
        auto& bp = buffer_pool();
        std::lock_guard<std::mutex> lk(bp.mu);
        omsi::log::info("gpu buffer pool hits=" + std::to_string(bp.hits) + " misses=" + std::to_string(bp.misses) +
                        " free_MB=" + std::to_string(bp.free_bytes >> 20));
    }
    if (d.terrain_lod_enabled && !d.lod_chunks.empty()) {
        // 1) adopt ONE finished job per frame (creates tiny upload-heap index buffers)
        HelloO3dRenderer::Impl::LodJobResult done;
        bool have_done = false;
        {
            std::lock_guard<std::mutex> lk(d.lod_shared->mu);
            if (!d.lod_shared->ready.empty()) {
                done = std::move(d.lod_shared->ready.back());
                d.lod_shared->ready.pop_back();
                have_done = true;
            }
        }
        if (have_done && done.chunk < d.mesh_chunks.size()) {
            auto& ch = d.mesh_chunks[done.chunk];
            if (ch.lod_capable && ch.lod_gen == done.gen) {
                for (int L = 0; L < GpuMeshChunk::kLodLevels; ++L) {
                    auto& dst = ch.lod_ib[L];
                    if (dst.buffer) d.lod_graveyard.emplace_back(d.lod_frame_counter, std::move(dst.buffer));
                    dst = GpuMeshChunk::LodIndexBuffer{};
                    const auto& src = done.idx[L];
                    if (src.empty()) continue;
                    const UINT64 bytes = static_cast<UINT64>(src.size()) * sizeof(std::uint32_t);
                    // (from the pool, where the graveyard puts it back: made here, four of them held up a frame)
                    dst.buffer = pool_acquire_buffer(d.device.Get(), D3D12_HEAP_TYPE_UPLOAD, bytes, D3D12_RESOURCE_STATE_GENERIC_READ,
                                                     D3D12_RESOURCE_STATE_GENERIC_READ, nullptr);
                    if (!dst.buffer) continue;
                    void* mapped = nullptr;
                    D3D12_RANGE rr{0, 0};
                    if (SUCCEEDED(dst.buffer->Map(0, &rr, &mapped)) && mapped) {
                        std::memcpy(mapped, src.data(), static_cast<std::size_t>(bytes));
                        dst.buffer->Unmap(0, nullptr);
                        dst.view.BufferLocation = dst.buffer->GetGPUVirtualAddress();
                        dst.view.SizeInBytes = static_cast<UINT>(bytes);
                        dst.view.Format = DXGI_FORMAT_R32_UINT;
                        dst.index_count = static_cast<std::uint32_t>(src.size());
                    } else dst.buffer.Reset();
                }
            }
            ch.lod_job_submitted = false;
        }
        // 2) submit at most one build job per frame (closest heavy tile first is not needed: one per frame)
        if (d.lod_shared->inflight.load() < 2) {
            for (const std::size_t ci : d.lod_chunks) {
                if (ci >= d.mesh_chunks.size()) continue;
                auto& ch = d.mesh_chunks[ci];
                if (!ch.lod_capable || ch.lod_job_submitted || ch.pick_positions.empty() || ch.pick_indices.empty())
                    continue;
                bool has_any = false;
                for (int L = 0; L < GpuMeshChunk::kLodLevels; ++L) has_any = has_any || ch.lod_ib[L].buffer;
                if (has_any) continue;
                ch.lod_job_submitted = true;
                auto shared = d.lod_shared;
                shared->inflight.fetch_add(1);
                const std::uint32_t gen = ch.lod_gen;
                const float bx0 = ch.meta.bbox_min[0], by0 = ch.meta.bbox_min[1];
                const float bx1 = ch.meta.bbox_max[0], by1 = ch.meta.bbox_max[1];
                auto pos = std::make_shared<std::vector<DirectX::XMFLOAT3>>(ch.pick_positions);
                auto idx = std::make_shared<std::vector<std::uint32_t>>(ch.pick_indices);
                omsi::JobSystem::global().submit_background([shared, ci, gen, pos, idx, bx0, by0, bx1, by1] {
                    HelloO3dRenderer::Impl::LodJobResult r;
                    r.chunk = ci;
                    r.gen = gen;
                    try {
                        omsi::gfx::dx12::terrain_lod::build_all_levels(*pos, *idx, bx0, by0, bx1, by1, r.idx);
                    } catch (...) {
                        for (auto& v : r.idx) v.clear();
                    }
                    {
                        std::lock_guard<std::mutex> lk(shared->mu);
                        shared->ready.push_back(std::move(r));
                    }
                    shared->inflight.fetch_sub(1);
                });
                break;
            }
        }
        // 3) level per chunk this frame, from the camera's XY distance to the tile's rectangle (not the
        // tile ring: standing by a tile border the neighbour, metres away, dropped to level 2 and its
        // simplified surface rose through the roads and crossings next to the camera). Full detail
        // within one tile width; a 10 % margin keeps a level until the camera is clearly past it.
        const float lod_tile = (std::max)(kTileW, kTileH);
        for (const std::size_t ci : d.lod_chunks) {
            if (ci >= d.mesh_chunks.size()) continue;
            auto& ch = d.mesh_chunks[ci];
            const int prev = ch.lod_level;
            ch.lod_level = 0;
            if (!ch.lod_capable) continue;
            const auto c = chunk_world_center(ch);
            const float hx = 0.5f * (ch.meta.bbox_max[0] - ch.meta.bbox_min[0]);
            const float hy = 0.5f * (ch.meta.bbox_max[1] - ch.meta.bbox_min[1]);
            const float dx = (std::max)(0.f, std::fabs(d.camera_world_pos[0] - c.x) - hx);
            const float dy = (std::max)(0.f, std::fabs(d.camera_world_pos[1] - c.y) - hy);
            const float dist = std::sqrt(dx * dx + dy * dy);
            const auto level_at = [&](float m) {
                return m < lod_tile ? 0 : m < 2.f * lod_tile ? 2 : m < 3.f * lod_tile ? 3 : 4;
            };
            int want = level_at(dist);
            if (want > prev) want = (std::max)(prev, level_at(dist - 0.1f * lod_tile)); // coarser: with margin
            while (want > 0 && !ch.lod_ib[want - 1].buffer) --want;
            ch.lod_level = static_cast<std::uint8_t>(want);
        }
    }

    // Terrain detail (cut) meshes: active while the chunk's tile is within detail_ring_max tiles of the camera.
    // One extra ring of hysteresis once active so a camera standing on the border does not flicker.
    if (!d.detail_chunks.empty()) {
        const int dcam_tx = static_cast<int>(std::floor((d.camera_world_pos[0] - kTileOx) / kTileW));
        const int dcam_ty = static_cast<int>(std::floor((d.camera_world_pos[1] - kTileOy) / kTileH));
        for (const std::size_t ci : d.detail_chunks) {
            if (ci >= d.mesh_chunks.size()) continue;
            auto& ch = d.mesh_chunks[ci];
            if (!ch.detail_ready || !ch.meta.visible) {
                ch.detail_active = false;
                continue;
            }
            const auto c = chunk_world_center(ch);
            const TileKey tk = tile_key_from_world(c.x, c.y);
            const int ring = (std::max)(std::abs(tk.x - dcam_tx), std::abs(tk.y - dcam_ty));
            ch.detail_active = ring <= ch.detail_ring_max + (ch.detail_active ? 1 : 0);
        }
    }

    // P3: single candidate list after tile + chunk frustum (once).
    // (the path rails apart: thousands of them, none needs sorting or its chunk read to be put in its list)
    std::vector<std::size_t> visible_chunks, visible_rails, odd_rails;
    const std::size_t cull_n = d.mesh_chunks.size();
    const auto cull_t0 = std::chrono::steady_clock::now();
    {
        auto& hot = d.cull_hot;
        const std::uint64_t epoch = d.cull_epoch;
        const auto refresh = [&](std::size_t i) {
            const CullHot next = cull_read(d.mesh_chunks[i]);
            if ((hot[i].flags | next.flags) & RI::kHotRail) ++d.rail_epoch;
            hot[i] = next;
            d.csm_memo[i].known = 0;
            d.cull_blocks[i / RI::kCullBlock].dirty = 1;
        };
        const std::size_t n_blocks = (cull_n + RI::kCullBlock - 1) / RI::kCullBlock;
        d.cull_blocks.resize(n_blocks);
        if (d.cull_seen_epoch != epoch || hot.size() > cull_n || d.cull_touched.size() > cull_n / 2) {
            hot.resize(cull_n);
            d.csm_memo.assign(cull_n, {});
            for (auto& bl : d.cull_blocks) bl.dirty = 1;
            const int parts = cull_n >= 2048 ? 16 : 1;
            RenderPool::get().run(parts, [&](int part) {
                const std::size_t a = cull_n * static_cast<std::size_t>(part) / static_cast<std::size_t>(parts);
                const std::size_t b = cull_n * static_cast<std::size_t>(part + 1) / static_cast<std::size_t>(parts);
                for (std::size_t i = a; i < b; ++i) hot[i] = cull_read(d.mesh_chunks[i]);
            });
            ++d.rail_epoch;
            ++d.cull_full_count;
            d.cull_seen_epoch = epoch;
        } else {
            const std::size_t old_n = hot.size();
            hot.resize(cull_n);
            d.csm_memo.resize(cull_n);
            for (std::size_t i = old_n; i < cull_n; ++i) refresh(i); // (appended since)
            for (const std::size_t i : d.cull_touched)
                if (i < old_n) refresh(i);
            // the slice of the sweep: an entry that differs belongs to a change nobody marked
            const std::size_t slice = (std::min)(cull_n, cull_n / 128u + 1u);
            for (std::size_t k = 0; k < slice; ++k) {
                if (d.cull_sweep >= cull_n) d.cull_sweep = 0;
                const std::size_t i = d.cull_sweep++;
                d.csm_memo[i].known = 0;
                const CullHot next = cull_read(d.mesh_chunks[i]);
                if (std::memcmp(&next, &hot[i], sizeof next) == 0) continue;
                ++d.cull_stale_count;
                refresh(i);
            }
        }
        d.cull_touched.clear();
        if (now_ns - d.rail_check_ns > 500000000ll) { // (the rails' look: read again twice a second at least)
            d.rail_check_ns = now_ns;
            ++d.rail_epoch;
        }

        // (after the refresh: it reads the packed entries, which stay as they are until the next frame)
        // The shadow cascades: recorded on a worker into their own command list while this thread records the
        // picture (they only read the chunks - the terrain LOD and detail meshes are decided above - and write the
        // upper half of the instance ring). Submitted before the main list (see the frame's ExecuteCommandLists).
        // On the main thread they were 8-13 ms of every cascade frame with the AI traffic moving.
        if (csm_pending) {
            const std::uint32_t fi = frame_index_;
            bool ready = true;
            if (!d.csm_alloc[fi]) {
                ready = SUCCEEDED(d.device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,
                                                                   IID_PPV_ARGS(d.csm_alloc[fi].GetAddressOf()))) &&
                        SUCCEEDED(d.device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, d.csm_alloc[fi].Get(), nullptr,
                                                              IID_PPV_ARGS(d.csm_list[fi].GetAddressOf()))) &&
                        SUCCEEDED(d.csm_list[fi]->Close());
            }
            if (ready) {
                auto job = std::make_shared<std::atomic<int>>(0);
                d.csm_job = job;
                auto* dd = &d;
                const int ci = csm_cascade_now, ci2 = csm_cascade_also;
                auto body = [dd, fi, ci, ci2, job]() {
                    int expect = 0;
                    if (!job->compare_exchange_strong(expect, 3)) return; // (the other side has it)
                    int result = 2;
                    const auto csm_t0 = std::chrono::steady_clock::now();
                    try {
                        auto& D = *dd;
                        throw_hr(D.csm_alloc[fi]->Reset(), "csm alloc reset");
                        throw_hr(D.csm_list[fi]->Reset(D.csm_alloc[fi].Get(), nullptr), "csm list reset");
                        // (its caster pass on this thread alone: the pool helpers are below normal and pinned to a core - while
                        //  tiles streamed in, one preempted holding a slice made this thread, and the frame, wait a whole
                        //  scheduler quantum: csm_wait 16-23 ms)
                        const UINT qs = fi * HelloO3dRenderer::kGpuStampCount;
                        if (D.timestamp_query_heap)
                            D.csm_list[fi]->EndQuery(D.timestamp_query_heap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, qs + 10u);
                        render_csm_pass(D, D.csm_list[fi].Get(), fi, ci, true, ci2);
                        if (D.timestamp_query_heap)
                            D.csm_list[fi]->EndQuery(D.timestamp_query_heap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, qs + 11u);
                        throw_hr(D.csm_list[fi]->Close(), "csm list close");
                        result = 1;
                    } catch (...) {
                    }
                    dd->csm_took_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - csm_t0).count();
                    job->store(result, std::memory_order_release);
                };
                d.csm_job_body = body;
                ShadowThread::get().submit(body);
            } else {
                render_csm_pass(d, fr.command_list.Get(), frame_index_, csm_cascade_now, false, csm_cascade_also); // (no list: as before)
            }
        }

        struct CullPart {
            std::vector<std::size_t> seen, rails, odd;
            std::size_t tested = 0, culled = 0;
        };
        static CullPart cull_parts[RenderPool::kHelpers + 1];
        CullPart* const cp = cull_parts;
        const bool rails_apart = d.pipeline_state_path_rail != nullptr;
        // (packed, one thread does a small map in less time than it takes to wake the others)
        const int parts = cull_n >= 16000 ? RenderPool::kHelpers + 1 : 1;
        const CullHot* const hp = hot.data();
        static const bool s_blocks = std::getenv("FEDITOR_NO_CULL_BLOCKS") == nullptr; // (A/B test switch)
        RenderPool::get().run(parts, [&](int part) {
            CullPart& out = cp[part];
            out.seen.clear();
            out.rails.clear();
            out.odd.clear();
            std::size_t tested = 0, culled = 0;
            const std::size_t ba = n_blocks * static_cast<std::size_t>(part) / static_cast<std::size_t>(parts);
            const std::size_t bb = n_blocks * static_cast<std::size_t>(part + 1) / static_cast<std::size_t>(parts);
            for (std::size_t bi = ba; bi < bb; ++bi) {
              auto& bl = d.cull_blocks[bi];
              const std::size_t a = bi * RI::kCullBlock, b = (std::min)(cull_n, a + RI::kCullBlock);
              if (bl.dirty) {
                  bl = {};
                  bl.dirty = 0;
                  for (int k = 0; k < 3; ++k) bl.mn[k] = 1.e30f, bl.mx[k] = -1.e30f;
                  for (std::size_t i = a; i < b; ++i) {
                      const CullHot& h = hp[i];
                      if (!(h.flags & RI::kHotLive)) continue;
                      if ((h.flags & RI::kHotAlways) || !(h.flags & RI::kHotFrustum)) {
                          bl.others = 1;
                          continue;
                      }
                      bl.boxed = 1;
                      // (with the margin hot_in_view gives each)
                      const float ext = (std::max)({h.mx[0] - h.mn[0], h.mx[1] - h.mn[1], h.mx[2] - h.mn[2]});
                      const float m = (std::min)(2.f + 0.15f * ext, 30.f) + 0.05f;
                      for (int k = 0; k < 3; ++k) {
                          bl.mn[k] = (std::min)(bl.mn[k], h.mn[k] - m);
                          bl.mx[k] = (std::max)(bl.mx[k], h.mx[k] + m);
                      }
                  }
              }
              const bool boxed_out = s_blocks && have_frustum && bl.boxed &&
                                     !omsi::aabb_in_frustum(cull_frustum, bl.mn[0], bl.mn[1], bl.mn[2], bl.mx[0], bl.mx[1], bl.mx[2]);
              if (s_blocks && !bl.others && (boxed_out || !bl.boxed)) continue;
              for (std::size_t i = a; i < b; ++i) {
                const CullHot& h = hp[i];
                if (!(h.flags & RI::kHotLive)) continue;
                if (boxed_out && (h.flags & (RI::kHotFrustum | RI::kHotAlways)) == RI::kHotFrustum) {
                    ++culled;
                    continue;
                }
                ++tested;
                if (!hot_in_view(h)) ++culled;
                else if (!(h.flags & RI::kHotRail)) out.seen.push_back(i);
                else if (rails_apart && (h.flags & RI::kHotRailPlain)) out.rails.push_back(i);
                else out.odd.push_back(i);
              }
            }
            out.tested = tested;
            out.culled = culled;
        });
        std::size_t ns = 0, nr = 0;
        for (int p = 0; p < parts; ++p) {
            ns += cp[p].seen.size() + cp[p].odd.size();
            nr += cp[p].rails.size();
        }
        visible_chunks.reserve(ns);
        visible_rails.reserve(nr);
        for (int p = 0; p < parts; ++p) {
            visible_chunks.insert(visible_chunks.end(), cp[p].seen.begin(), cp[p].seen.end());
            visible_rails.insert(visible_rails.end(), cp[p].rails.begin(), cp[p].rails.end());
            odd_rails.insert(odd_rails.end(), cp[p].odd.begin(), cp[p].odd.end());
            d.perf_chunks_tested += cp[p].tested;
            d.perf_chunks_culled += cp[p].culled;
        }
    }
    // What stands wholly behind the walls of the picture is left out (occlusion.hpp): in a city more than half of what
    // the frustum lets through. The nearest and largest solid meshes are the walls. FEDITOR_NO_OCCLUSION=1: all drawn
    static const bool s_occ_off = std::getenv("FEDITOR_NO_OCCLUSION") != nullptr;
    d.occ_hidden = d.occ_walls = 0;
    d.occ_ms = 0.0;
    if (!s_occ_off && have_frustum && visible_chunks.size() >= 1200 && scene_vp.Width >= 320.f && scene_vp.Height >= 200.f) {
        const auto occ_t0 = std::chrono::steady_clock::now();
        const CullHot* const hp = d.cull_hot.data();
        struct Wall {
            float score;
            std::uint32_t chunk;
            const omsi::gfx::occlusion::Mesh* mesh;
        };
        static std::vector<Wall> walls;
        walls.clear();
        for (const std::size_t i : visible_chunks) {
            const CullHot& h = hp[i];
            if (!(h.flags & RI::kHotWall)) continue;
            float r2 = 0.f, d2 = 0.f;
            for (int k = 0; k < 3; ++k) {
                const float half = 0.5f * (h.mx[k] - h.mn[k]);
                const float off = (std::max)(std::fabs(0.5f * (h.mx[k] + h.mn[k]) - d.camera_world_pos[k]) - half, 0.f);
                r2 += half * half;
                d2 += off * off;
            }
            const float score = r2 / (d2 + 25.f);
            if (score > 0.0025f) walls.push_back({score, static_cast<std::uint32_t>(i), nullptr}); // (over ~1/20 of its distance)
        }
        const std::size_t kWalls = simple_now ? 120 : 300; // (a slow processor: fewer walls, a smaller picture; what it hides is as sure)
        const auto nearer = [](const Wall& a, const Wall& b) { return a.score != b.score ? a.score > b.score : a.chunk < b.chunk; };
        if (walls.size() > kWalls) {
            std::nth_element(walls.begin(), walls.begin() + kWalls, walls.end(), nearer);
            walls.resize(kWalls);
        }
        std::sort(walls.begin(), walls.end(), nearer);
        // their large solid triangles, taken once per mesh from the copy the mouse picks with (a little each frame)
        std::size_t tris = 0, read = 0, n_walls = 0;
        for (Wall& w : walls) {
            const auto& c = d.mesh_chunks[w.chunk];
            std::size_t own = c.pick_positions.empty() ? c.pick_src : w.chunk;
            if (own >= d.mesh_chunks.size()) continue;
            const auto& g = d.mesh_chunks[own];
            if (g.pick_positions.empty() || g.pick_indices.empty()) continue;
            auto it = d.occ_meshes.find(own);
            if (it == d.occ_meshes.end() || it->second.src != g.pick_positions.data() || it->second.count != g.pick_indices.size() ||
                it->second.gen != g.lod_gen) {
                if (read > 40000) continue; // (the next frame's)
                read += g.pick_indices.size() / 3 + 200;
                auto& om = d.occ_meshes[own];
                om.src = g.pick_positions.data();
                om.count = g.pick_indices.size();
                om.gen = g.lod_gen;
                om.mesh.xyz.clear();
                static std::vector<std::pair<float, std::uint32_t>> big;
                big.clear();
                for (const auto& b : c.opaque_batches) {
                    if (b.alpha_mode != MatlAlphaMode::opaque || b.is_text_texture || b.is_shadow || b.is_on_surface || b.no_zwrite ||
                        b.no_zcheck || b.mirror_index >= 0 || b.pbr_opacity_map)
                        continue;
                    const std::size_t e = (std::min)(g.pick_indices.size(), static_cast<std::size_t>(b.index_start) + b.index_count);
                    for (std::size_t k = b.index_start; k + 2 < e; k += 3) {
                        const std::uint32_t i0 = g.pick_indices[k], i1 = g.pick_indices[k + 1], i2 = g.pick_indices[k + 2];
                        if (i0 >= g.pick_positions.size() || i1 >= g.pick_positions.size() || i2 >= g.pick_positions.size()) continue;
                        const auto &p = g.pick_positions[i0], &q = g.pick_positions[i1], &s = g.pick_positions[i2];
                        const float ax = q.x - p.x, ay = q.y - p.y, az = q.z - p.z, bx = s.x - p.x, by = s.y - p.y, bz = s.z - p.z;
                        const float nx = ay * bz - az * by, ny = az * bx - ax * bz, nz = ax * by - ay * bx;
                        const float area = 0.5f * std::sqrt(nx * nx + ny * ny + nz * nz);
                        if (area >= 0.4f) big.emplace_back(area, static_cast<std::uint32_t>(k));
                    }
                }
                constexpr std::size_t kMeshTris = 700;
                if (big.size() > kMeshTris) {
                    std::nth_element(big.begin(), big.begin() + kMeshTris, big.end(), std::greater<>());
                    big.resize(kMeshTris);
                }
                // (the largest, up to 97 % of their area: the hundreds of small ones after them hide next to nothing)
                std::sort(big.begin(), big.end(), std::greater<>());
                float whole = 0.f, sum = 0.f;
                for (const auto& t : big) whole += t.first;
                std::size_t n_big = 0;
                while (n_big < big.size() && (n_big < 60 || sum < 0.97f * whole)) sum += big[n_big++].first;
                big.resize(n_big);
                om.mesh.xyz.reserve(big.size() * 9);
                for (const auto& [area, k] : big)
                    for (std::size_t v = k; v < k + 3u; ++v) {
                        const auto& p = g.pick_positions[g.pick_indices[v]];
                        om.mesh.xyz.insert(om.mesh.xyz.end(), {p.x, p.y, p.z});
                    }
                it = d.occ_meshes.find(own);
            }
            if (it->second.mesh.xyz.empty() || tris > (simple_now ? 5000u : 16000u)) continue;
            w.mesh = &it->second.mesh;
            tris += w.mesh->tris();
            ++n_walls;
        }
        d.occ_walls = n_walls;
        if (n_walls > 0) {
            omsi::gfx::occlusion::Mat vp;
            std::memcpy(vp.m, d.view_proj_transposed_.m, sizeof vp.m);
            // (half the picture's width, a quarter of its height: the gaps between houses are upright)
            d.occ.begin((std::min)(static_cast<int>(scene_vp.Width) / (simple_now ? 3 : 2), 1280), (std::min)(static_cast<int>(scene_vp.Height) / 4, 540), vp,
                        d.clip_x_mirrored);
            constexpr int kP = RenderPool::kHelpers + 1;
            static std::vector<omsi::gfx::occlusion::ScreenTri> lists_xy[kP];
            for (auto& l : lists_xy) l.clear();
            const auto project = [&](int p, int k) {
                const Wall& w = walls[static_cast<std::size_t>(k)];
                if (w.mesh) d.occ.project(*w.mesh, d.mesh_chunks[w.chunk].local_world_transposed.m, lists_xy[p]);
            };
            constexpr int kBands = kP * 2;
            const int rows = d.occ.height() / omsi::gfx::occlusion::Buffer::kTile;
            const auto band = [&](int, int b) {
                d.occ.draw_band(rows * b / kBands * omsi::gfx::occlusion::Buffer::kTile,
                                rows * (b + 1) / kBands * omsi::gfx::occlusion::Buffer::kTile, lists_xy, kP);
            };
            static std::vector<std::uint8_t> gone;
            gone.assign(visible_chunks.size(), 0);
            constexpr int kTests = kP * 4;
            const auto test = [&](int, int p) {
                const std::size_t a = visible_chunks.size() * static_cast<std::size_t>(p) / kTests;
                const std::size_t b = visible_chunks.size() * static_cast<std::size_t>(p + 1) / kTests;
                // (eight neighbours in one box first: hidden, all of them are; three of four are, behind a street's houses)
                for (std::size_t g = a; g < b; g += 8) {
                    const std::size_t e = (std::min)(b, g + 8);
                    float mn[3]{1.e30f, 1.e30f, 1.e30f}, mx[3]{-1.e30f, -1.e30f, -1.e30f};
                    int n = 0;
                    for (std::size_t k = g; k < e; ++k) {
                        const CullHot& h = hp[visible_chunks[k]];
                        if (h.flags & (RI::kHotNoHide | RI::kHotAlways)) continue;
                        ++n;
                        for (int x = 0; x < 3; ++x) {
                            mn[x] = (std::min)(mn[x], h.mn[x]);
                            mx[x] = (std::max)(mx[x], h.mx[x]);
                        }
                    }
                    if (n == 0) continue;
                    const bool all = n > 1 && d.occ.hidden(mn, mx);
                    for (std::size_t k = g; k < e; ++k) {
                        const CullHot& h = hp[visible_chunks[k]];
                        if (h.flags & (RI::kHotNoHide | RI::kHotAlways)) continue;
                        gone[k] = all || d.occ.hidden(h.mn, h.mx) ? 1 : 0;
                    }
                }
            };
            // [PERF] The three steps in one round of the helpers: called three times, a third of the time went into waking
            // them. Whoever is awake takes the next piece; a step begins when every piece of the one before is done (a
            // piece taken is on a running thread, so nobody waits for one asleep).
            struct Step {
                std::atomic<int> next{0}, done{0};
                int n = 0;
            } steps[3];
            steps[0].n = static_cast<int>(walls.size());
            steps[1].n = kBands;
            steps[2].n = kTests;
            const auto work = [&steps](int s, int p, const auto& fn) {
                Step& st = steps[s];
                for (int k; (k = st.next.fetch_add(1, std::memory_order_relaxed)) < st.n;) {
                    try {
                        fn(p, k);
                    } catch (...) { // (no memory for a list: a wall less)
                    }
                    st.done.fetch_add(1, std::memory_order_release);
                }
                for (int spins = 0; st.done.load(std::memory_order_acquire) < st.n; ++spins) {
                    if (spins < 4000) _mm_pause();
                    else std::this_thread::yield();
                }
            };
            RenderPool::get().run(kP, [&](int p) {
                work(0, p, project);
                work(1, p, band);
                work(2, p, test);
            });
            std::size_t keep = 0;
            for (std::size_t k = 0; k < visible_chunks.size(); ++k)
                if (!gone[k]) visible_chunks[keep++] = visible_chunks[k];
            d.occ_hidden = visible_chunks.size() - keep;
            visible_chunks.resize(keep);
        }
        d.occ_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - occ_t0).count();
    }
    const std::size_t visible_n = visible_chunks.size() + visible_rails.size() + odd_rails.size();
    d.perf_chunks_visible = visible_n;
    d.perf_visible_objects_est = visible_n;
    d.perf_cull_ms =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - cull_t0).count();

    // Per-tile and geometry statistics: every visible chunk is read, so only on the 60-frame report's frame.
    const bool cull_report_frame = (d.perf_report_frames == 59u);
    std::vector<std::size_t> report_chunks;
    std::unordered_set<TileKey, TileKeyHash> tiles_visible;
    if (cull_report_frame) {
        report_chunks = visible_chunks;
        report_chunks.insert(report_chunks.end(), visible_rails.begin(), visible_rails.end());
        report_chunks.insert(report_chunks.end(), odd_rails.begin(), odd_rails.end());
        for (const std::size_t i : report_chunks) {
            const auto& c = d.mesh_chunks[i];
            const auto center = chunk_world_center(c);
            tiles_visible.insert(tile_key_from_world(center.x, center.y));
            const std::uint64_t vb = c.vertex_buffer_view.SizeInBytes;
            const std::uint64_t ib = c.index_buffer_view.SizeInBytes;
            d.perf_geometry_bytes_visible += vb + ib;
            d.perf_vertices_visible += c.vertex_buffer_view.StrideInBytes
                                            ? vb / c.vertex_buffer_view.StrideInBytes
                                            : 0;
            const std::uint64_t index_stride =
                c.index_buffer_view.Format == DXGI_FORMAT_R16_UINT ? 2ull : 4ull;
            d.perf_indices_visible += ib / index_stride;
            d.perf_material_batches += c.opaque_batches.size() + c.alpha_batches.size() +
                                       c.alpha_nozwrite_batches.size() + c.shadow_batches.size();
        }
    }
    d.perf_tiles_seen = tiles_visible.size(); // (the tiles seen are those with something visible, as before)
    d.perf_tiles_visible = tiles_visible.size();

    // On the report frame only, identify the spatial/asset hotspots. This is the
    // "exact zone" diagnostic: 300 m buckets approximate the map tile grid, and
    // mesh_file identifies the individual O3D/SCO prototype contributing work.
    d.perf_hotspots.clear();
    if (d.perf_report_frames == 59u) {
        struct Hot {
            std::uint64_t bytes = 0;
            std::uint64_t chunks = 0;
            std::uint64_t batches = 0;
        };
        std::unordered_map<TileKey, Hot, TileKeyHash> hot_tiles;
        std::unordered_map<std::string, Hot> hot_meshes;
        hot_tiles.reserve(128);
        hot_meshes.reserve(256);

        for (const std::size_t i : report_chunks) {
            const auto& c = d.mesh_chunks[i];
            const std::uint64_t bytes =
                static_cast<std::uint64_t>(c.vertex_buffer_view.SizeInBytes) +
                static_cast<std::uint64_t>(c.index_buffer_view.SizeInBytes);
            const auto center = chunk_world_center(c);
            auto& ht = hot_tiles[tile_key_from_world(center.x, center.y)];
            ht.bytes += bytes;
            ++ht.chunks;
            ht.batches += c.opaque_batches.size() + c.alpha_batches.size() +
                          c.alpha_nozwrite_batches.size() + c.shadow_batches.size();

            auto& hm = hot_meshes[c.meta.mesh_file];
            hm.bytes += bytes;
            ++hm.chunks;
            hm.batches += c.opaque_batches.size() + c.alpha_batches.size() +
                          c.alpha_nozwrite_batches.size() + c.shadow_batches.size();
        }

        std::vector<std::pair<TileKey, Hot>> tiles(hot_tiles.begin(), hot_tiles.end());
        std::sort(tiles.begin(), tiles.end(), [](const auto& a, const auto& b) {
            return a.second.bytes > b.second.bytes;
        });
        std::vector<std::pair<std::string, Hot>> meshes(hot_meshes.begin(), hot_meshes.end());
        std::sort(meshes.begin(), meshes.end(), [](const auto& a, const auto& b) {
            return a.second.bytes > b.second.bytes;
        });

        std::ostringstream hs;
        hs << "HOTSPOTS";
        const std::size_t nt = (std::min)(tiles.size(), std::size_t{8});
        for (std::size_t i = 0; i < nt; ++i) {
            const auto& [tk, h] = tiles[i];
            hs << " tile" << i << "=(" << tk.x << "," << tk.y << ")"
               << ":chunks=" << h.chunks
               << ",MB=" << (static_cast<double>(h.bytes) / (1024.0 * 1024.0))
               << ",batches=" << h.batches;
        }
        const std::size_t nm = (std::min)(meshes.size(), std::size_t{8});
        for (std::size_t i = 0; i < nm; ++i) {
            const auto& [name, h] = meshes[i];
            hs << " mesh" << i << "=" << name
               << ":chunks=" << h.chunks
               << ",MB=" << (static_cast<double>(h.bytes) / (1024.0 * 1024.0))
               << ",batches=" << h.batches;
        }
        d.perf_hotspots = hs.str();
    }

    // distance to an object's origin (its chunks share the world matrix, so they tie and keep file order);
    // chunks baked in world space (identity matrix) use their box centre
    auto object_dist2_from = [](const GpuMeshChunk& c, const float eye[3]) -> float {
        const auto& m = c.local_world_transposed;
        float x = m._14, y = m._24, z = m._34;
        if (x == 0.f && y == 0.f && z == 0.f) {
            const float* mn = c.aabb_cache_valid ? c.aabb_cache_min : c.meta.bbox_min;
            const float* mx = c.aabb_cache_valid ? c.aabb_cache_max : c.meta.bbox_max;
            x = 0.5f * (mn[0] + mx[0]); y = 0.5f * (mn[1] + mx[1]); z = 0.5f * (mn[2] + mx[2]);
        }
        const float dx = x - eye[0], dy = y - eye[1], dz = z - eye[2];
        return dx * dx + dy * dy + dz * dz;
    };
    auto object_dist2 = [&](const GpuMeshChunk& c) -> float { return object_dist2_from(c, d.camera_world_pos); };
    // [PERF] The order solid things are drawn in, the nearest first: what they hide is not lit. The layers never change
    // places with the view: things, then roads and [surface] objects in the order they came (two that lie in one plane
    // would swap as the eye moves), then the terrain, then what is laid over all of it without a depth of its own.
    // The meshes of one object keep their order too, but for its saloon: last, seen from outside.
    struct DrawKey {
        int layer;
        float dist;
        int saloon;
        std::size_t at; // its place in the order they came
        std::size_t n;  // how many go with it (an instanced group)
        bool operator<(const DrawKey& o) const {
            if (layer != o.layer) return layer < o.layer;
            if (dist != o.dist) return dist < o.dist;
            if (saloon != o.saloon) return saloon < o.saloon;
            return at < o.at;
        }
    };
    const auto draw_key = [&](const GpuMeshChunk& c, const float eye[3], std::size_t at) -> DrawKey {
        DrawKey k{0, 0.f, 0, at, 1};
        bool laid_over = c.decal || c.render_phase == WorldRenderPhase::OnSurface || c.opacity < 0.995f || c.invert_color || c.wireframe;
        for (const auto& b : c.opaque_batches)
            laid_over = laid_over || b.is_on_surface || b.is_text_texture || b.no_zwrite || b.no_zcheck || b.alpha_mode == MatlAlphaMode::alpha_blend;
        if (laid_over) k.layer = 3;
        else if (is_terrain_chunk(c)) k.layer = 2;
        else if (ground_kind(c) != 0) k.layer = 1;
        else {
            k.dist = object_dist2_from(c, eye);
            k.saloon = c.interior ? 1 : 0;
        }
        return k;
    };
    // P4: sort once by shared VB for bind sharing, then classify into draw lists.
    const auto sort_t0 = std::chrono::steady_clock::now();
    // (the keys read once: compared through the chunks, every comparison was several cache misses)
    {
        struct SortKey {
            std::uint64_t vb;
            std::uint64_t look; // clones that look the same side by side: an instanced group takes only those
            std::size_t idx;    // (see draw_list_instanced)
        };
        const auto less = [](const SortKey& a, const SortKey& b) {
            if (a.vb != b.vb) return a.vb < b.vb;
            if (a.look != b.look) return a.look < b.look;
            return a.idx < b.idx;
        };
        // (a quarter each on the frame's helpers, then merged; the path rails are not among them, the few that take
        //  another list than the rails' go last, unsorted)
        constexpr int kSortParts = RenderPool::kHelpers + 1;
        static std::vector<SortKey> part_keys[kSortParts], merged[2], all;
        const auto sort_part = [&](int p) {
            auto& keys = part_keys[p];
            keys.clear();
            const std::size_t a = visible_chunks.size() * static_cast<std::size_t>(p) / kSortParts;
            const std::size_t b = visible_chunks.size() * static_cast<std::size_t>(p + 1) / kSortParts;
            for (std::size_t n = a; n < b; ++n) {
                const std::size_t i = visible_chunks[n];
                const auto& ch = d.mesh_chunks[i];
                std::uint64_t look = 0;
                if (!ch.opaque_batches.empty()) look = ch.opaque_batches.front().srv_gpu.ptr;
                else if (!ch.alpha_batches.empty()) look = ch.alpha_batches.front().srv_gpu.ptr;
                keys.push_back(SortKey{ch.vertex_buffer_view.BufferLocation, look, i});
            }
            std::sort(keys.begin(), keys.end(), less);
        };
        if (visible_chunks.size() > 1024) RenderPool::get().run(kSortParts, sort_part);
        else for (int p = 0; p < kSortParts; ++p) sort_part(p);
        static_assert(kSortParts == 4);
        for (int m = 0; m < 2; ++m) {
            merged[m].resize(part_keys[m * 2].size() + part_keys[m * 2 + 1].size());
            std::merge(part_keys[m * 2].begin(), part_keys[m * 2].end(), part_keys[m * 2 + 1].begin(),
                       part_keys[m * 2 + 1].end(), merged[m].begin(), less);
        }
        all.resize(merged[0].size() + merged[1].size());
        std::merge(merged[0].begin(), merged[0].end(), merged[1].begin(), merged[1].end(), all.begin(), less);
        std::size_t out = 0;
        for (const auto& k : all) visible_chunks[out++] = k.idx;
        visible_chunks.insert(visible_chunks.end(), odd_rails.begin(), odd_rails.end());
    }
    d.perf_sort_ms =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - sort_t0).count();

    struct VisibleDrawLists {
        std::vector<std::size_t> presurface_opaque;
        std::vector<std::size_t> presurface_alpha;
        std::vector<std::size_t> terrain;
        std::vector<std::size_t> surface_opaque;
        std::vector<std::size_t> surface_alpha;
        std::vector<std::size_t> shadow;
        std::vector<std::size_t> wireframe;
        std::vector<std::size_t> alpha_nozwrite;
        std::vector<std::size_t> invert;
        std::vector<std::size_t> ghost; // editor opacity < 1: drawn last, far to near
        std::vector<std::size_t> rails; // editor path rails: after the scene, over the ground
        std::vector<std::size_t> ground_cores;  // surface chunks with ground alpha-2 batches (their opaque cores)
        std::vector<std::size_t> vehicle_cores; // split_blend chunks (vehicles' alpha-2 cores)
    } lists;
    lists.rails = std::move(visible_rails);
    lists.presurface_opaque.reserve(visible_chunks.size() / 8 + 4);
    lists.surface_opaque.reserve(visible_chunks.size() / 2 + 4);

    const auto classify_t0 = std::chrono::steady_clock::now();
    for (auto& m : d.mirrors) m.seen_px = 0.f;
    const float mirror_px_per_unit = 0.5f * scene_vp.Height / (std::max)(std::tan(d.camera_fov_y * 0.5f), 1.e-3f);
    for (std::size_t i : visible_chunks) {
        const auto& chunk = d.mesh_chunks[i];
        if (chunk.mirror_glass && d.mirror_draw >= 0) {
            // mirrors' glasses: which are in the picture, and how big
            const auto& w = chunk.local_world_transposed;
            const auto& v = d.view_proj_transposed_;
            for (const auto& g : *chunk.mirror_glass) {
                const float x = w._11 * g.mid.x + w._12 * g.mid.y + w._13 * g.mid.z + w._14;
                const float y = w._21 * g.mid.x + w._22 * g.mid.y + w._23 * g.mid.z + w._24;
                const float z = w._31 * g.mid.x + w._32 * g.mid.y + w._33 * g.mid.z + w._34;
                const float cx = v._11 * x + v._12 * y + v._13 * z + v._14;
                const float cy = v._21 * x + v._22 * y + v._23 * z + v._24;
                const float cw = v._41 * x + v._42 * y + v._43 * z + v._44;
                if (cw < -g.radius || std::fabs(cx) > cw + g.radius * (1.f + std::hypot(v._11, v._12, v._13)) ||
                    std::fabs(cy) > cw + g.radius * (1.f + std::hypot(v._21, v._22, v._23)))
                    continue;
                const float dist = std::hypot(x - d.camera_world_pos[0], y - d.camera_world_pos[1], z - d.camera_world_pos[2]);
                auto& m = d.mirrors[g.index];
                m.seen_px = (std::max)(m.seen_px, 2.f * g.radius / (std::max)(dist, 0.1f) * mirror_px_per_unit);
            }
        }
        if (chunk.invert_color) {
            lists.invert.push_back(i);
            continue;
        }
        if (chunk.wireframe) {
            lists.wireframe.push_back(i);
            continue;
        }
        if (is_terrain_chunk(chunk)) {
            lists.terrain.push_back(i);
            continue;
        }
        if (chunk.opacity < 0.995f) {
            // A see-through chunk drawn in its own phase was overwritten by everything behind it drawn
            // later (it writes no depth): it vanished or showed the wrong things. After the scene.
            lists.ghost.push_back(i);
            continue;
        }
        if (skip_presurface(chunk)) {
            lists.presurface_opaque.push_back(i);
            lists.presurface_alpha.push_back(i);
            continue;
        }
        // (each pass's list only holds the chunks with batches for it: every pass walked every visible chunk -
        //  9-10k - and the per-chunk call returned at once for most of them)
        if (!chunk.opaque_batches.empty()) lists.surface_opaque.push_back(i);
        if (!chunk.alpha_batches.empty()) {
            lists.surface_alpha.push_back(i);
            if (ground_kind(chunk) != 0) lists.ground_cores.push_back(i);
        }
        if (d.draw_shadow_decals && !chunk.shadow_batches.empty()) lists.shadow.push_back(i);
        if (!chunk.alpha_nozwrite_batches.empty()) lists.alpha_nozwrite.push_back(i);
        if (chunk.split_blend && (!chunk.alpha_batches.empty() || !chunk.alpha_nozwrite_batches.empty()))
            lists.vehicle_cores.push_back(i);
    }
    if (simple_now && lists.surface_opaque.size() > 2) {
        // (what shares a vertex buffer stays together: it is drawn as one instanced group)
        static std::vector<DrawKey> keys;
        static std::vector<std::size_t> was;
        keys.clear();
        was = lists.surface_opaque;
        const auto vb_of = [&](std::size_t k) { return d.mesh_chunks[was[k]].vertex_buffer_view.BufferLocation; };
        for (std::size_t a = 0; a < was.size();) {
            DrawKey key = draw_key(d.mesh_chunks[was[a]], d.camera_world_pos, a);
            std::size_t e = a + 1;
            for (; e < was.size() && vb_of(e) == vb_of(a); ++e) {
                const DrawKey k = draw_key(d.mesh_chunks[was[e]], d.camera_world_pos, e);
                key.layer = (std::max)(key.layer, k.layer);
                key.dist = (std::min)(key.dist, k.dist);
            }
            key.n = e - a;
            if (key.layer != 0) key.dist = 0.f;
            keys.push_back(key);
            a = e;
        }
        std::sort(keys.begin(), keys.end());
        std::size_t out = 0;
        for (const DrawKey& k : keys)
            for (std::size_t j = 0; j < k.n; ++j) lists.surface_opaque[out++] = was[k.at + j];
    }
    // Which mirror is drawn this frame: only one whose glass is in the picture (one was drawn every frame, round robin,
    // seen or not - a quarter of the frame's GPU time), gfx.mirror_hz times a second each, a small one far off 8 times; the one
    // waiting longest first.
    d.mirror_now = -1;
    if (d.mirror_draw >= 0) {
        const double now_s = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
        double most = 0.9;
        const double hz = d.gfx.mirror_hz > 0 ? static_cast<double>(d.gfx.mirror_hz) : 1000.0; // (small far ones a quarter)
        for (int i = 0; i < static_cast<int>(d.mirror_views.size()) && i < HelloO3dRenderer::Impl::kMaxMirrors; ++i) {
            auto& m = d.mirrors[i];
            if (!m.ready || m.seen_px < 6.f) continue;
            const double late = m.drawn ? (now_s - m.last) * (m.seen_px > 70.f ? hz : (std::min)(hz, 8.0)) : 1.0e9;
            if (late <= most) continue;
            most = late;
            d.mirror_now = i;
        }
        // (a side of the live reflections is due: the mirror waits one frame, the two together made the longest frames)
        if (d.env_was_seen && d.gfx.live_reflections && (d.env_wait < -1 || d.env_hurry > 0)) d.mirror_now = -1;
        if (d.mirror_now >= 0) d.mirrors[d.mirror_now].last = now_s;
    }
    d.perf_classify_ms =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - classify_t0).count();

    // OMSI TMap.Render order: PreSurfaces â†’ ground â†’ terrain â†’ surface opaque â†’ surface alpha
    // â†’ shadow decals â†’ wireframe â†’ alpha_nozwrite â†’ invert.
    const auto record_t0 = std::chrono::steady_clock::now();
    const auto gstamp = [&](UINT k) {
        if (d.timestamp_query_heap)
            fr.command_list->EndQuery(d.timestamp_query_heap.Get(), D3D12_QUERY_TYPE_TIMESTAMP,
                                      frame_index_ * HelloO3dRenderer::kGpuStampCount + k);
    };
    d.stamps_full[frame_index_] = d.timestamp_query_heap != nullptr;
    // (REC_PASS: ms per pass of the record, logged with the draw stats - where the 10 ms go)
    double rec_ms[8]{};
    std::size_t rec_n[8]{};
    auto rec_lap_t = record_t0;
    auto rec_lap = [&](int k, std::size_t n) {
        const auto t = std::chrono::steady_clock::now();
        rec_ms[k] += std::chrono::duration<double, std::milli>(t - rec_lap_t).count();
        rec_n[k] += n;
        rec_lap_t = t;
    };
    // [PERF] Depth prepass of the big opaque meshes (buildings, roads, vehicles near by). The pixel shader is the
    // dear part of the picture (filtered shadows, 16x anisotropic, lights) and the opaque list goes by vertex
    // buffer, the terrain first of all: ground and walls behind other walls were shaded in full and then covered.
    // With the depth laid first the GPU rejects them before shading. The colour passes are the same draws with the
    // same depth test and writes, so the picture is the same. OMSI_ZPREPASS=0 turns it off.
    static const bool s_zpre = [] {
        const char* e = std::getenv("OMSI_ZPREPASS");
        // Not through Vulkan: its compiler may work the position out in another order with no pixel shader behind it. Near
        // by, where a large number is taken from another, that is more than the margin: the object fails against its own
        // depth and is not there, while farther off it is.
        if (!e || !*e) return gfx::backend::active() != gfx::backend::Kind::Vulkan;
        return *e != '0';
    }();
    // Only where shading is what costs: with a light scene (low presets) it was draw calls for nothing. Off again well
    // under the level that turned it on, so it does not flip from frame to frame.
    static bool s_zpre_worth = false;
    if (d.perf_last_gpu_world_ms > 4.5) s_zpre_worth = true;
    else if (d.perf_last_gpu_world_ms > 0.0 && d.perf_last_gpu_world_ms < 2.0) s_zpre_worth = false;
    // (nor with the short shaders and no shadows: every triangle twice costs more; it goes nearest first instead)
    bool z_prepass = s_zpre && s_zpre_worth && !(simple_now && std::abs(env_globals_frame[40]) < 0.5f) && have_frustum && d.pipeline_state_zpre[HelloO3dRenderer::Impl::kZPre - 1].Get() != nullptr;
    if (z_prepass) {
        // (it takes instance slots of its own: only while all the frame's draws fit in the ring with it - a colour
        //  draw left out for want of a slot would show a hole where its depth is)
        const std::size_t cap = (d.csm_ready && d.sun_shadow_enable > 0.5f)
                                    ? HelloO3dRenderer::Impl::kMaxInstancesPerDraw / 2
                                    : HelloO3dRenderer::Impl::kMaxInstancesPerDraw;
        const std::size_t need =
            2 * lists.surface_opaque.size() + 3 * lists.presurface_opaque.size() + 3 * lists.terrain.size() +
            3 * lists.surface_alpha.size() + lists.ground_cores.size() + 2 * lists.vehicle_cores.size() +
            lists.shadow.size() + lists.alpha_nozwrite.size() + 2 * lists.wireframe.size() + 2 * lists.invert.size() +
            3 * lists.rails.size() + 6 * lists.ghost.size() + std::size_t{512} +
            (d.mirror_now >= 0 ? std::size_t{10000} : std::size_t{0});
        z_prepass = need < cap;
    }
    // (the pass's state on a fresh list: what the frame set up before recording)
    auto set_scene_state = [&](ID3D12GraphicsCommandList* cl) {
        cl->SetGraphicsRootSignature(d.root_signature.Get());
        cl->SetDescriptorHeaps(1, heaps);
        cl->RSSetViewports(1, &scene_vp);
        cl->RSSetScissorRects(1, &scene_sc);
        cl->OMSetRenderTargets(1, &rtv_handle, FALSE, &d.dsv_cpu);
        if (d.csm_ready && d.shadow_cb_gpu) {
            cl->SetGraphicsRootConstantBufferView(4, d.shadow_cb_gpu);
            cl->SetGraphicsRootDescriptorTable(5, d.csm_srv_gpu);
        }
        cl->SetGraphicsRoot32BitConstants(2, 45, env_globals_frame, 11);
        cl->SetPipelineState(d.pipeline_state.Get());
        cl->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    };
    static const bool s_mt_off = std::getenv("OMSI_NO_MT_RECORD") != nullptr; // (A/B test switch)
    // (the lists recorded one after another on a PC without helper threads cost more than one list)
    bool parallel = !s_mt_off && lists.surface_opaque.size() >= 1200 && RenderPool::get().helpers() > 0;
    // [PERF] Fewer than that: the prepass, the ground and the opaque pass go to one thread beside this one, which records the
    // alpha phase and the rest meanwhile (OMSI_REC_ASIDE=0: one after the other).
    static const bool s_aside = [] {
        const char* e = std::getenv("OMSI_REC_ASIDE");
        return !(e && *e == '0');
    }();
    bool aside = !parallel && !s_mt_off && s_aside && RenderPool::get().helpers() >= 3 &&
                 lists.surface_opaque.size() + lists.terrain.size() >= 150;
    const std::uint32_t rec_fi = frame_index_;
    // worker lists / allocators and the tail list (made once)
    const bool more_lists = parallel || aside;
    for (int w = 0; (parallel || aside) && w < HelloO3dRenderer::Impl::kRecWorkers; ++w) {
        if (!d.rec_alloc[rec_fi][w] &&
            FAILED(d.device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,
                                                    IID_PPV_ARGS(d.rec_alloc[rec_fi][w].GetAddressOf()))))
            parallel = aside = false;
        if ((parallel || aside) && !d.rec_list[w]) {
            if (FAILED(d.device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, d.rec_alloc[rec_fi][w].Get(),
                                                   nullptr, IID_PPV_ARGS(d.rec_list[w].GetAddressOf()))) ||
                FAILED(d.rec_list[w]->Close()))
                parallel = aside = false;
        }
    }
    if (more_lists && (parallel || aside) && !d.rec_tail[rec_fi]) {
        // (made on an idle allocator: the frame's own has the head open on it, and a second list there is refused - every
        //  frame, so nothing was ever recorded in parallel. It is reset onto the frame's once the head is closed)
        const HRESULT hr = d.device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, d.rec_alloc[rec_fi][0].Get(), nullptr,
                                                       IID_PPV_ARGS(d.rec_tail[rec_fi].GetAddressOf()));
        if (FAILED(hr) || FAILED(d.rec_tail[rec_fi]->Close())) {
            d.rec_tail[rec_fi].Reset();
            parallel = aside = false;
        }
    }
    static int s_said = -1;
    if (lists.surface_opaque.size() >= 1200 && s_said != (parallel ? 1 : 0)) {
        s_said = parallel ? 1 : 0;
        omsi::log::info(parallel ? "opaque pass: recorded in parallel" : "opaque pass: recorded on one thread");
    }
    // The depth prepass and the ground: on a list of their own beside the opaque parts when those go to the workers (on
    // this thread before them they were half a millisecond and more of every frame).
    const auto record_ground = [&](ID3D12GraphicsCommandList* const gl) {
    const auto gstamp = [&](UINT k) {
        if (d.timestamp_query_heap)
            gl->EndQuery(d.timestamp_query_heap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, frame_index_ * HelloO3dRenderer::kGpuStampCount + k);
    };
    if (z_prepass) {
        static thread_local std::vector<std::size_t> zlist;
        zlist.clear();
        const float px_per_unit = 0.5f * scene_vp.Height / (std::max)(std::tan(d.camera_fov_y * 0.5f), 1.e-3f);
        // (not what a hole is cut in: with its depth there already, what shows through the hole was never drawn)
        static thread_local std::vector<std::size_t> holes;
        holes.clear();
        for (const std::size_t i : lists.presurface_alpha)
            if (!d.mesh_chunks[i].alpha_batches.empty() && d.mesh_chunks[i].aabb_cache_valid) holes.push_back(i);
        const auto cut = [&](const GpuMeshChunk& c) {
            return std::any_of(holes.begin(), holes.end(), [&](std::size_t h) {
                const auto& o = d.mesh_chunks[h];
                for (int k = 0; k < 3; ++k)
                    if (o.aabb_cache_min[k] > c.aabb_cache_max[k] + 0.05f || o.aabb_cache_max[k] < c.aabb_cache_min[k] - 0.05f) return false;
                return true;
            });
        };
        for (const std::size_t i : lists.surface_opaque) {
            const auto& c = d.mesh_chunks[i];
            if (!holes.empty() && c.aabb_cache_valid && cut(c)) continue;
            if (c.screen_space || c.wind_sway || c.decal || c.render_phase == WorldRenderPhase::OnSurface ||
                !c.aabb_cache_valid)
                continue;
            float dist2 = 0.f, rad2 = 0.f;
            for (int k = 0; k < 3; ++k) {
                const float half = 0.5f * (c.aabb_cache_max[k] - c.aabb_cache_min[k]);
                const float off = 0.5f * (c.aabb_cache_max[k] + c.aabb_cache_min[k]) - d.camera_world_pos[k];
                rad2 += half * half;
                dist2 += off * off;
            }
            if (dist2 > rad2) {
                // worth its vertices: at least ~14 px in radius, and not a mesh of tiny triangles
                const float r_px2 = rad2 / dist2 * px_per_unit * px_per_unit;
                if (r_px2 < 200.f) continue;
                const UINT istride = c.index_buffer_view.Format == DXGI_FORMAT_R16_UINT ? 2u : 4u;
                const float tris = static_cast<float>(c.index_buffer_view.SizeInBytes / istride) / 3.f;
                if (tris * 6.f > r_px2 * 3.14f) continue;
            }
            zlist.push_back(i);
        }
        if (!zlist.empty()) {
            auto* cl = gl;
            cl->OMSetRenderTargets(0, nullptr, FALSE, &d.dsv_cpu);
            const float zero_obj[16]{}; // (the vertex shader reads the sway flag: no draw has set it yet)
            cl->SetGraphicsRoot32BitConstants(2, 11, zero_obj, 0);
            cl->SetGraphicsRoot32BitConstants(2, 3, zero_obj, 13);
            t_z_prepass = true;
            draw_list_instanced(zlist, [](const GpuMeshChunk& c) -> const std::vector<MaterialDrawBatch>& {
                return c.opaque_batches;
            });
            t_z_prepass = false;
            cl->OMSetRenderTargets(1, &rtv_handle, FALSE, &d.dsv_cpu);
        }
        if (!parallel && !aside) rec_lap(7, zlist.size());
    }
    gstamp(12);
    if (sky_there) {
        draw_sky_pass(d, gl, frame_index_, static_cast<float>(scene_vp.Width), static_cast<float>(scene_vp.Height));
        set_scene_state(gl); // (it has a root signature of its own)
        t_rc->bc.vb = t_rc->bc.ib = 0;
        t_rc->bc.pso = nullptr;
        t_rc->bc.srv_valid = false;
    }
    gstamp(3);
    draw_list_instanced(lists.presurface_opaque, [](const GpuMeshChunk& c) -> const std::vector<MaterialDrawBatch>& {
        return c.opaque_batches;
    });
    draw_list_instanced(lists.presurface_alpha, [](const GpuMeshChunk& c) -> const std::vector<MaterialDrawBatch>& {
        return c.alpha_batches;
    });
    for (std::size_t i : lists.presurface_alpha)
        draw_chunk_batches(d.mesh_chunks[i], d.mesh_chunks[i].alpha_nozwrite_batches, false);
    if (d.has_ground_plane) draw_chunk_batches(d.ground_chunk, d.ground_chunk.opaque_batches, false);
    // Cut detail meshes of nearby terrain tiles (their uncut base is drawn behind them as an underlay).
    // (the detail first: the underlay lies 40 cm below it and was shaded in full only to be covered)
    if (!d.detail_chunks.empty()) for (std::size_t i : visible_chunks) {
        const auto& dc = d.mesh_chunks[i];
        if (dc.detail_ready && dc.detail_active && !dc.detail_batches.empty())
            draw_chunk_batches(dc, dc.detail_batches, false, false, false, true);
    }
    for (std::size_t i : lists.terrain) {
        if (const auto& tc = d.mesh_chunks[i]; tc.detail_ready && tc.detail_active && tc.detail_alone) continue;
        draw_chunk_batches(d.mesh_chunks[i], d.mesh_chunks[i].opaque_batches, false);
        draw_chunk_batches(d.mesh_chunks[i], d.mesh_chunks[i].alpha_batches, false);
    }
    gstamp(4);
    };
    // (aside: what the other thread does, and the end of it - waited for before anything it reads is changed, and before
    //  this function is left whatever happens)
    std::function<void()> aside_body;
    std::shared_ptr<std::atomic<int>> aside_state; // 0 waiting, 1 at it, 2 done, 3 failed
    std::uint32_t aside_draws = 0, aside_binds = 0;
    struct AsideWait {
        std::function<void()>& body;
        std::shared_ptr<std::atomic<int>>& state;
        void wait() {
            if (!state) return;
            if (state->load(std::memory_order_acquire) == 0) body(); // (not begun: here, now)
            for (int spins = 0; state->load(std::memory_order_acquire) < 2; ++spins) {
                if (spins < 4000) _mm_pause();
                else std::this_thread::yield();
            }
        }
        ~AsideWait() { wait(); }
    } aside_wait{aside_body, aside_state};
    const auto aside_join = [&] {
        if (!aside_state) return;
        aside_wait.wait();
        if (aside_state->load(std::memory_order_acquire) == 3) {
            auto* const failed = static_cast<ID3D12CommandList*>(d.rec_list[HelloO3dRenderer::Impl::kRecWorkers - 1].Get());
            d.rec_pre.erase(std::remove(d.rec_pre.begin(), d.rec_pre.end(), failed), d.rec_pre.end());
        }
        worker_draws += aside_draws;
        worker_vb_binds += aside_binds;
        aside_state.reset();
    };
    if (!parallel && !aside) record_ground(fr.command_list.Get());
    rec_lap(0, lists.presurface_opaque.size() + lists.presurface_alpha.size() + lists.terrain.size());
    // Trees + repeated SCOs (same VB after sort) â†’ one DrawIndexedInstanced.
    {
        auto opaque_getter = [](const GpuMeshChunk& c) -> const std::vector<MaterialDrawBatch>& {
            return c.opaque_batches;
        };
        const auto& ops = lists.surface_opaque;
        static std::uint32_t s_diag_frames = 0;
    // OMSI_DRAW_DIAG: which meshes the opaque list is made of (by file) and how many vertex buffers they really use
    if ((s_diag_frames++ % 300u) == 0u && std::getenv("OMSI_DRAW_DIAG")) {
        std::unordered_map<std::string, std::pair<int, std::unordered_set<std::uint64_t>>> by;
        std::unordered_set<std::uint64_t> vbs;
        for (const std::size_t i : ops) {
            const auto& c = d.mesh_chunks[i];
            auto& e = by[c.meta.mesh_file];
            ++e.first;
            e.second.insert(c.vertex_buffer_view.BufferLocation);
            vbs.insert(c.vertex_buffer_view.BufferLocation);
        }
        std::vector<std::pair<int, std::string>> top;
        for (const auto& [k, v] : by)
            top.emplace_back(v.first, k + " vb=" + std::to_string(v.second.size()));
        std::sort(top.begin(), top.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
        std::string s = "DRAWDIAG visible=" + std::to_string(visible_chunks.size()) + " pre_o=" + std::to_string(lists.presurface_opaque.size()) +
                        " terrain=" + std::to_string(lists.terrain.size()) + " s_alpha=" + std::to_string(lists.surface_alpha.size()) +
                        " nozw=" + std::to_string(lists.alpha_nozwrite.size()) + " shadow=" + std::to_string(lists.shadow.size()) +
                        " ghost=" + std::to_string(lists.ghost.size()) + " rails=" + std::to_string(lists.rails.size()) +
                        " wire=" + std::to_string(lists.wireframe.size()) + " opaque=" + std::to_string(ops.size()) +
                        " distinct_vb=" + std::to_string(vbs.size()) + " files=" + std::to_string(by.size()) + " top:";
        for (std::size_t t = 0; t < top.size() && t < 25; ++t) s += " [" + std::to_string(top[t].first) + " " + top[t].second + "]";
        omsi::log::info(s);
    }
        constexpr int kW = HelloO3dRenderer::Impl::kRecOpaque;
        const std::uint32_t fi = frame_index_;
        if (aside) {
            throw_hr(fr.command_list->Close(), "head close");
            const auto state = std::make_shared<std::atomic<int>>(0);
            aside_body = [&, state, opaque_getter, fi] {
                int expect = 0;
                if (!state->compare_exchange_strong(expect, 1)) return; // (the other side has it, or had it: nothing here is read)
                RecCtx* const prev = t_rc;
                bool ok = false;
                try {
                    constexpr int kG = HelloO3dRenderer::Impl::kRecWorkers - 1;
                    auto* cl = d.rec_list[kG].Get();
                    throw_hr(d.rec_alloc[fi][kG]->Reset(), "aside alloc reset");
                    throw_hr(cl->Reset(d.rec_alloc[fi][kG].Get(), d.pipeline_state.Get()), "aside list reset");
                    set_scene_state(cl);
                    RecCtx ctx{cl, {}};
                    t_rc = &ctx;
                    record_ground(cl);
                    draw_list_instanced(lists.surface_opaque, opaque_getter);
                    throw_hr(cl->Close(), "aside list close");
                    aside_draws = ctx.bc.draws;
                    aside_binds = ctx.bc.vb_binds;
                    ok = true;
                } catch (...) {
                    t_z_prepass = false;
                    // (left open it would refuse every Reset from here on: no ground and no houses in any later frame)
                    if (auto* const open = d.rec_list[HelloO3dRenderer::Impl::kRecWorkers - 1].Get()) (void)open->Close();
                }
                t_rc = prev;
                state->store(ok ? 2 : 3, std::memory_order_release);
            };
            aside_state = state;
            RecordThread::get().submit(aside_body);
            throw_hr(d.rec_tail[fi]->Reset(fr.allocator.Get(), d.pipeline_state.Get()), "tail reset");
            std::swap(fr.command_list, d.rec_tail[fi]); // (fr.command_list: the tail; rec_tail: this frame's head)
            set_scene_state(fr.command_list.Get());
            d.rec_pre.clear();
            d.rec_pre.push_back(d.rec_tail[fi].Get());
            d.rec_pre.push_back(d.rec_list[HelloO3dRenderer::Impl::kRecWorkers - 1].Get());
            main_rc.cl = fr.command_list.Get();
            main_rc.bc.vb = main_rc.bc.ib = 0;
            main_rc.bc.pso = nullptr;
            main_rc.bc.srv_valid = false;
        } else if (!parallel) {
            draw_list_instanced(ops, opaque_getter);
        } else {
            // parts cut where the vertex buffer changes (an instanced group stays whole)
            // (cut by work, not by count: a chunk costs about one draw per material - equal counts left one
            // part with the many-material buildings and the frame waited for it)
            std::vector<std::uint32_t> wsum(ops.size() + 1, 0u);
            for (std::size_t k = 0; k < ops.size(); ++k)
                wsum[k + 1] = wsum[k] + 1u + static_cast<std::uint32_t>(opaque_getter(d.mesh_chunks[ops[k]]).size());
            std::size_t cuts[kW + 1]{};
            cuts[kW] = ops.size();
            for (int w = 1; w < kW; ++w) {
                const std::uint32_t target = static_cast<std::uint32_t>(static_cast<std::uint64_t>(wsum.back()) * w / kW);
                const std::size_t by_work = static_cast<std::size_t>(std::lower_bound(wsum.begin(), wsum.end(), target) - wsum.begin());
                std::size_t k = (std::max)(cuts[w - 1], (std::min)(by_work, ops.size()));
                while (k > 0 && k < ops.size() &&
                       d.mesh_chunks[ops[k]].vertex_buffer_view.BufferLocation ==
                           d.mesh_chunks[ops[k - 1]].vertex_buffer_view.BufferLocation)
                    ++k;
                cuts[w] = k;
            }
            throw_hr(fr.command_list->Close(), "head close");
            std::vector<std::size_t> parts[kW];
            for (int w = 0; w < kW; ++w) parts[w].assign(ops.begin() + static_cast<std::ptrdiff_t>(cuts[w]),
                                                          ops.begin() + static_cast<std::ptrdiff_t>(cuts[w + 1]));
            std::uint32_t pdraws[kW]{}, pbinds[kW]{}, ground_draws = 0, ground_binds = 0;
            bool pok[kW]{};
            bool ground_ok = false;
            RenderPool::get().run(
                kW + 1,
                [&](int part) {
                    const int w = part - 1;
                    if (w < 0) { // (first: the longest)
                        RecCtx* const prev = t_rc;
                        try {
                            constexpr int kG = HelloO3dRenderer::Impl::kRecWorkers - 1;
                            auto* cl = d.rec_list[kG].Get();
                            throw_hr(d.rec_alloc[fi][kG]->Reset(), "ground alloc reset");
                            throw_hr(cl->Reset(d.rec_alloc[fi][kG].Get(), d.pipeline_state.Get()), "ground list reset");
                            set_scene_state(cl);
                            RecCtx ctx{cl, {}};
                            t_rc = &ctx;
                            record_ground(cl);
                            throw_hr(cl->Close(), "ground list close");
                            ground_draws = ctx.bc.draws;
                            ground_binds = ctx.bc.vb_binds;
                            ground_ok = true;
                        } catch (...) {
                            t_z_prepass = false;
                        }
                        t_rc = prev;
                        return;
                    }
                    try {
                        auto* cl = d.rec_list[w].Get();
                        throw_hr(d.rec_alloc[fi][w]->Reset(), "rec alloc reset");
                        throw_hr(cl->Reset(d.rec_alloc[fi][w].Get(), d.pipeline_state.Get()), "rec list reset");
                        set_scene_state(cl);
                        RecCtx ctx{cl, {}};
                        RecCtx* prev = t_rc;
                        t_rc = &ctx;
                        draw_list_instanced(parts[w], opaque_getter);
                        t_rc = prev;
                        throw_hr(cl->Close(), "rec list close");
                        pdraws[w] = ctx.bc.draws;
                        pbinds[w] = ctx.bc.vb_binds;
                        pok[w] = true;
                    } catch (...) {
                        t_rc = &main_rc; // (the caller runs parts too)
                    }
                });
            // the tail: the rest of the frame, on the frame's allocator (the head is closed)
            throw_hr(d.rec_tail[fi]->Reset(fr.allocator.Get(), d.pipeline_state.Get()), "tail reset");
            std::swap(fr.command_list, d.rec_tail[fi]); // (fr.command_list: the tail; rec_tail: this frame's head)
            set_scene_state(fr.command_list.Get());
            d.rec_pre.clear();
            d.rec_pre.push_back(d.rec_tail[fi].Get());
            if (ground_ok) d.rec_pre.push_back(d.rec_list[HelloO3dRenderer::Impl::kRecWorkers - 1].Get());
            worker_draws += ground_draws;
            worker_vb_binds += ground_binds;
            for (int w = 0; w < kW; ++w) {
                if (pok[w]) d.rec_pre.push_back(d.rec_list[w].Get());
                worker_draws += pdraws[w];
                worker_vb_binds += pbinds[w];
            }
            main_rc.cl = fr.command_list.Get();
            main_rc.bc.vb = 0;
            main_rc.bc.ib = 0;
            main_rc.bc.pso = nullptr;
            main_rc.bc.srv_valid = false;
        }
    }
    gstamp(5);
    rec_lap(1, lists.surface_opaque.size());
    // opaque cores of the ground layers' alpha-2 materials, with depth (see ground_kind)
    ground_core_pass = true;
    for (std::size_t i : lists.ground_cores) {
        const auto& c = d.mesh_chunks[i];
        draw_chunk_batches(c, c.alpha_batches, false);
    }
    ground_core_pass = false;
    vehicle_core_pass = true;
    for (std::size_t i : lists.vehicle_cores) {
        const auto& c = d.mesh_chunks[i];
        if (!c.alpha_batches.empty()) draw_chunk_batches(c, c.alpha_batches, false);
        if (!c.alpha_nozwrite_batches.empty()) draw_chunk_batches(c, c.alpha_nozwrite_batches, false);
    }
    vehicle_core_pass = false;
    // [matl_alpha] 2 materials that write depth (Omsi.exe keeps ZWRITEENABLE on unless [matl_noZwrite]) are
    // drawn as Omsi.exe draws a model: mesh by mesh in the order of its file (OMSI SDK: glass meshes go last
    // in model.cfg / .sco so the interior behind them is drawn first). Instanced in VB order, a bus body
    // could be drawn before its interior and hide it with its window depth. Objects far to near.
    rec_lap(2, 0);
    std::vector<std::size_t> zblend_chunks;
    for (std::size_t i : lists.surface_alpha) {
        const auto& c = d.mesh_chunks[i];
        if (ground_kind(c) != 0) continue;
        for (const auto& b : c.alpha_batches)
            if (b.alpha_mode == MatlAlphaMode::alpha_blend) {
                zblend_chunks.push_back(i);
                break;
            }
    }
    ground_split_active = true;
    blend_filter = zblend_chunks.empty() ? 0 : 1;
    draw_list_instanced(lists.surface_alpha, [](const GpuMeshChunk& c) -> const std::vector<MaterialDrawBatch>& {
        return c.alpha_batches;
    });
    blend_filter = 0;
    ground_split_active = false;
    rec_lap(3, lists.surface_alpha.size());
    if (!zblend_chunks.empty()) {
        std::vector<std::pair<float, std::size_t>> keyed;
        keyed.reserve(zblend_chunks.size());
        for (std::size_t i : zblend_chunks) keyed.emplace_back(object_dist2(d.mesh_chunks[i]), i);
        std::sort(keyed.begin(), keyed.end(), [](const auto& a, const auto& b) {
            if (a.first != b.first) return a.first > b.first;
            return a.second < b.second; // same object: file order
        });
        blend_filter = 2;
        // [PERF] The flat trees that are large in the picture: their solid texels first, the nearest tree first and with
        // depth, then the see-through rest of everything in its order. Drawn only from far to near, every tree of a row
        // was lit in full and then covered by the next. Same picture. OMSI_TREE_CORES=0: as before.
        static const bool s_tree_cores = [] {
            const char* e = std::getenv("OMSI_TREE_CORES");
            if (!e || !*e) return gfx::backend::active() != gfx::backend::Kind::Vulkan; // (two pipelines over the same tree: as the prepass)
            return *e != '0';
        }();
        static std::vector<std::uint8_t> cored;
        cored.assign(keyed.size(), 0);
        if (s_tree_cores && have_frustum && d.pipeline_state_double_sided) {
            const float ppu = 0.5f * scene_vp.Height / (std::max)(std::tan(d.camera_fov_y * 0.5f), 1.e-3f);
            const float screen = scene_vp.Width * scene_vp.Height;
            float covered = 0.f;
            std::uint32_t n_trees = 0;
            for (std::size_t k = 0; k < keyed.size(); ++k) {
                const auto& c = d.mesh_chunks[keyed[k].second];
                UINT leaves = 0;
                if (!c.wind_sway || !c.aabb_cache_valid || crown_of(c, leaves)) continue;
                float dist2 = 0.f, rad2 = 0.f;
                for (int a = 0; a < 3; ++a) {
                    const float half = 0.5f * (c.aabb_cache_max[a] - c.aabb_cache_min[a]);
                    const float off = 0.5f * (c.aabb_cache_max[a] + c.aabb_cache_min[a]) - d.camera_world_pos[a];
                    rad2 += half * half;
                    dist2 += off * off;
                }
                // (a small one is drawn from small pictures of its texture, where hardly a texel is solid)
                const float r_px2 = rad2 / (std::max)(dist2, 1.f) * ppu * ppu;
                if (r_px2 < 1600.f) continue;
                cored[k] = 1;
                covered += (std::min)(1.6f * r_px2, screen); // (the boards fill about half of their sphere's disc)
                ++n_trees;
            }
            // (worth it only where trees stand behind trees; and never a tree without its core for want of a slot)
            const std::uint32_t room = (d.csm_ready && d.sun_shadow_enable > 0.5f) ? HelloO3dRenderer::Impl::kMaxInstancesPerDraw / 2
                                                                                  : HelloO3dRenderer::Impl::kMaxInstancesPerDraw;
            // (the opaque pass may still be taking its slots on another thread)
            const std::size_t taken = std::atomic_ref<std::uint32_t>(d.instance_write_cursor).load() + 2 * lists.surface_opaque.size() +
                                      3 * lists.terrain.size() + n_trees + 2 * keyed.size() + std::size_t{4096};
            if (covered > 0.4f * screen && taken < room) {
                tree_core_pass = true;
                for (std::size_t k = keyed.size(); k-- > 0;) {
                    if (!cored[k]) continue;
                    const auto& c = d.mesh_chunks[keyed[k].second];
                    draw_chunk_batches(c, c.alpha_batches, false);
                }
                tree_core_pass = false;
            } else {
                std::fill(cored.begin(), cored.end(), std::uint8_t{0});
            }
        }
        for (std::size_t k = 0; k < keyed.size(); ++k) {
            const auto& c = d.mesh_chunks[keyed[k].second];
            tree_rest = cored[k] != 0;
            draw_chunk_batches(c, c.alpha_batches, false);
        }
        tree_rest = false;
        blend_filter = 0;
    }
    gstamp(6);
    rec_lap(4, zblend_chunks.size());
    if (d.draw_shadow_decals) {
        for (std::size_t i : lists.shadow)
            draw_chunk_batches(d.mesh_chunks[i], d.mesh_chunks[i].shadow_batches, true);
    }
    for (std::size_t i : lists.wireframe) {
        const auto& chunk = d.mesh_chunks[i];
        if (!chunk.opaque_batches.empty())
            draw_chunk_batches(chunk, chunk.opaque_batches, false, false, true);
        if (!chunk.alpha_batches.empty())
            draw_chunk_batches(chunk, chunk.alpha_batches, false, false, true);
    }
    static const bool s_no_nozw = std::getenv("FEDITOR_SKIP_NOZW") != nullptr; // (diagnostics: what the glass costs)
    for (std::size_t i : lists.alpha_nozwrite)
        if (!s_no_nozw) draw_chunk_batches(d.mesh_chunks[i], d.mesh_chunks[i].alpha_nozwrite_batches, false);
    // [PERF] Path rails merged: every rail was its own mesh and its own draw (1500 of the 1550 draws of a
    // 2000 m view with paths on). Rails with their vertices on the CPU (set_chunk_merge_vertices) that look the
    // same - texture, colour, opacity, phase - and lie in the same 128 m cell are drawn as ONE mesh; a cell is
    // rebuilt only when its members or their look change (a hovered rail moves to its own group), about 1 ms of
    // rebuilding per frame: while moving, rails come and go in many cells at once (256 m cells, all of them at
    // once, took 2-7 ms each); a cell left for the next frame has its rails drawn one by one. All of them, not
    // only those in the frustum: the GPU clips the rest, and the groups do not change as the camera turns.
    // Anything else (no CPU vertices, several batches, a world matrix) is drawn one by one as before.
    // OMSI_RAIL_MERGE=0 turns it off.
    static const bool s_rail_merge = [] {
        const char* e = std::getenv("OMSI_RAIL_MERGE");
        return !(e && *e == '0');
    }();
    static std::vector<std::uint8_t> rail_merged; // (per chunk: drawn in a merged cell this frame)
    rail_merged.assign(d.mesh_chunks.size(), 0);
    bool any_rail_merged = false;
    if (s_rail_merge && !d.rail_cpu_verts.empty() && !t_mirror_pass) {
        static const DirectX::XMFLOAT4X4 kIdT = [] {
            DirectX::XMFLOAT4X4 m;
            DirectX::XMStoreFloat4x4(&m, DirectX::XMMatrixIdentity());
            return m;
        }();
        auto mixh = [](std::uint64_t h, std::uint64_t v) { return (h ^ (v + 0x9E3779B97F4A7C15ull + (h << 6) + (h >> 2))) * 1099511628211ull; };
        auto fbits = [](float f) {
            std::uint32_t u;
            std::memcpy(&u, &f, 4);
            return static_cast<std::uint64_t>(u);
        };
        struct Cand {
            std::uint64_t key;
            std::size_t chunk;
        };
        // (the classification only changes with a rail - its look or visibility moves rail_epoch - or with its
        //  vertices: while neither moved, last frame's groups are this frame's, nothing walked)
        static std::vector<Cand> cands;
        static std::uint64_t s_c_epoch = 0, s_c_gen = ~std::uint64_t{0};
        static std::size_t s_c_chunks = 0, s_c_n = 0;
        const bool reuse = s_c_epoch == d.rail_epoch && s_c_gen == d.rail_cpu_gen && s_c_chunks == d.mesh_chunks.size() &&
                           s_c_n == d.rail_cpu_verts.size();
        // (a change that names no chunk moves the rails' epoch too, though the rails themselves stay: their keys are
        //  worked out on the frame's helpers and, when none changed, last frame's groups serve again unsorted)
        struct RailRef {
            std::size_t chunk;
            const HelloO3dRenderer::Impl::RailCpuVerts* rv;
        };
        static std::vector<RailRef> refs;
        static std::vector<std::uint64_t> ref_keys, ref_prev;
        static std::uint64_t s_r_gen = ~std::uint64_t{0};
        static std::size_t s_r_n = ~std::size_t{0}, s_r_chunks = 0;
        const bool same_refs = s_r_gen == d.rail_cpu_gen && s_r_n == d.rail_cpu_verts.size() && s_r_chunks == d.mesh_chunks.size();
        if (!same_refs) {
            refs.clear();
            refs.reserve(d.rail_cpu_verts.size());
            for (auto it = d.rail_cpu_verts.begin(); it != d.rail_cpu_verts.end();) {
                if (it->first >= d.mesh_chunks.size()) {
                    it = d.rail_cpu_verts.erase(it);
                    continue;
                }
                refs.push_back({it->first, &it->second}); // (a node of the map: stays put until it is erased)
                ++it;
            }
            s_r_gen = d.rail_cpu_gen;
            s_r_n = d.rail_cpu_verts.size();
            s_r_chunks = d.mesh_chunks.size();
        }
        const auto rail_key = [&](const RailRef& ref) -> std::uint64_t { // 0 = drawn on its own
            const auto& c = d.mesh_chunks[ref.chunk];
            const auto& rv = *ref.rv;
            if (!c.path_rail || !c.meta.visible || c.invert_color || c.wireframe || c.screen_space || !d.pipeline_state_path_rail)
                return 0;
            const int kinds = (c.opaque_batches.empty() ? 0 : 1) + (c.alpha_batches.empty() ? 0 : 1) +
                              (c.alpha_nozwrite_batches.empty() ? 0 : 1);
            if (kinds != 1) return 0;
            const int kind = !c.opaque_batches.empty() ? 0 : (!c.alpha_batches.empty() ? 1 : 2);
            const auto& bl = kind == 0 ? c.opaque_batches : (kind == 1 ? c.alpha_batches : c.alpha_nozwrite_batches);
            if (bl.size() != 1) return 0;
            const auto& b = bl.front();
            if (b.index_start != 0 || b.index_count != c.pick_indices.size() || rv.verts.size() != c.pick_positions.size() ||
                rv.verts.empty() || b.mirror_index >= 0 || c.lod_level != 0 || c.detail_active)
                return 0;
            if (std::memcmp(&c.local_world_transposed, &kIdT, sizeof kIdT) != 0) return 0;
            const auto& p0 = rv.verts.front().position;
            const auto cx = static_cast<std::int64_t>(std::floor(p0[0] / 128.f));
            const auto cy = static_cast<std::int64_t>(std::floor(p0[1] / 128.f));
            std::uint64_t k = 1469598103934665603ull;
            k = mixh(k, static_cast<std::uint64_t>(cx));
            k = mixh(k, static_cast<std::uint64_t>(cy));
            k = mixh(k, static_cast<std::uint64_t>(kind));
            k = mixh(k, b.srv_gpu.ptr);
            k = mixh(k, (b.has_texture ? 1u : 0u) | (b.no_zwrite ? 2u : 0u) | (b.no_zcheck ? 4u : 0u) |
                            (b.is_presurface ? 8u : 0u) | (b.is_on_surface ? 16u : 0u) | (b.double_sided ? 32u : 0u) |
                            (b.is_shadow ? 64u : 0u) | (b.is_text_texture ? 128u : 0u) |
                            (static_cast<std::uint64_t>(static_cast<int>(b.alpha_mode)) << 8));
            k = mixh(k, fbits(b.uv_off_x) | (fbits(b.uv_off_y) << 32));
            k = mixh(k, fbits(b.alpha_scale) | (fbits(b.alpha_ref) << 32));
            k = mixh(k, fbits(c.highlight) | (fbits(c.highlight_r) << 32));
            k = mixh(k, fbits(c.highlight_g) | (fbits(c.highlight_b) << 32));
            k = mixh(k, fbits(c.opacity) | (static_cast<std::uint64_t>(static_cast<int>(c.render_phase)) << 32));
            k = mixh(k, (c.surface_bias ? 1u : 0u) | (c.decal ? 2u : 0u) | (c.fixed_lit ? 4u : 0u) |
                            (c.is_presurface ? 8u : 0u) | (c.wind_sway ? 16u : 0u));
            return k ? k : 1;
        };
        bool same_keys = reuse;
        if (!reuse) {
            ref_keys.assign(refs.size(), 0);
            constexpr int kRailParts = RenderPool::kHelpers + 1;
            const auto part_of = [&](int part) {
                const std::size_t a = refs.size() * static_cast<std::size_t>(part) / kRailParts;
                const std::size_t b = refs.size() * static_cast<std::size_t>(part + 1) / kRailParts;
                for (std::size_t i = a; i < b; ++i) ref_keys[i] = rail_key(refs[i]);
            };
            if (refs.size() > 256) RenderPool::get().run(kRailParts, part_of);
            else for (int p = 0; p < kRailParts; ++p) part_of(p);
            same_keys = same_refs && ref_keys == ref_prev;
            if (!same_keys) {
                cands.clear();
                for (std::size_t i = 0; i < refs.size(); ++i)
                    if (ref_keys[i]) cands.push_back({ref_keys[i], refs[i].chunk});
                ref_prev = ref_keys;
            }
        }
        if (!same_keys) {
            std::sort(cands.begin(), cands.end(), [](const Cand& a, const Cand& b) {
                return a.key != b.key ? a.key < b.key : a.chunk < b.chunk;
            });
        }
        if (!reuse) {
            s_c_epoch = d.rail_epoch;
            s_c_gen = d.rail_cpu_gen;
            s_c_chunks = d.mesh_chunks.size();
            s_c_n = d.rail_cpu_verts.size();
        }
        const std::uint64_t frame_no = d.lod_frame_counter;
        static std::uint64_t s_rm_frames = 0, s_rm_rebuilds = 0, s_rm_groups = 0, s_rm_cands = 0;
        static double s_rm_ms = 0.0;
        const auto rm_t0 = std::chrono::steady_clock::now();
        double rm_rebuild_ms = 0.0; // (spent on rebuilding cells this frame; the first one always goes)
        for (std::size_t g0 = 0; g0 < cands.size();) {
            std::size_t g1 = g0;
            std::uint64_t sig = 1469598103934665603ull;
            while (g1 < cands.size() && cands[g1].key == cands[g0].key) {
                if (!same_keys) {
                    sig = mixh(sig, cands[g1].chunk);
                    sig = mixh(sig, d.rail_cpu_verts[cands[g1].chunk].gen);
                }
                ++g1;
            }
            auto& grp = d.rail_groups[cands[g0].key];
            if (same_keys) sig = grp.sig;
            grp.last_frame = frame_no;
            bool ok = grp.buf != nullptr && grp.sig == sig;
            ++s_rm_groups;
            if (!ok && rm_rebuild_ms >= 1.0) {
                // left for the next frame. Without its buffer it is not taken for a current one there, with this
                // signature it is the right one even if no key changes in between
                if (grp.buf) d.lod_graveyard.emplace_back(d.lod_frame_counter + 8u, std::move(grp.buf));
                grp.buf.Reset();
                grp.sig = sig;
                g0 = g1;
                continue;
            }
            if (!ok) {
                const auto rb_t0 = std::chrono::steady_clock::now();
                ++s_rm_rebuilds;
                // (re)build the cell's merged mesh: the members' vertices one after another, their indices moved on
                std::size_t nv = 0, ni = 0;
                for (std::size_t g = g0; g < g1; ++g) {
                    nv += d.rail_cpu_verts[cands[g].chunk].verts.size();
                    ni += d.mesh_chunks[cands[g].chunk].pick_indices.size();
                }
                const UINT64 vbytes = static_cast<UINT64>(nv) * sizeof(omsi::o3d::Vertex);
                const UINT64 ioff = (vbytes + 255ull) & ~255ull;
                const UINT64 total = ioff + static_cast<UINT64>(ni) * sizeof(std::uint32_t);
                Microsoft::WRL::ComPtr<ID3D12Resource> buf;
                const CD3DX12_HEAP_PROPERTIES upload_heap(D3D12_HEAP_TYPE_UPLOAD);
                const CD3DX12_RESOURCE_DESC desc = CD3DX12_RESOURCE_DESC::Buffer(total);
                void* mapped = nullptr;
                if (nv > 0 && nv < 0xFFFFFFFFull &&
                    (buf = pool_acquire_buffer(d.device.Get(), D3D12_HEAP_TYPE_UPLOAD, total, D3D12_RESOURCE_STATE_GENERIC_READ,
                                               D3D12_RESOURCE_STATE_GENERIC_READ, nullptr)) &&
                    SUCCEEDED(buf->Map(0, nullptr, &mapped))) {
                    auto* vdst = static_cast<omsi::o3d::Vertex*>(mapped);
                    auto* idst = reinterpret_cast<std::uint32_t*>(static_cast<std::uint8_t*>(mapped) + ioff);
                    std::uint32_t base = 0;
                    float bmn[3] = {1.e30f, 1.e30f, 1.e30f}, bmx[3] = {-1.e30f, -1.e30f, -1.e30f};
                    grp.members.clear();
                    for (std::size_t g = g0; g < g1; ++g) {
                        const auto& vv = d.rail_cpu_verts[cands[g].chunk].verts;
                        const auto& ii = d.mesh_chunks[cands[g].chunk].pick_indices;
                        std::memcpy(vdst, vv.data(), vv.size() * sizeof(omsi::o3d::Vertex));
                        vdst += vv.size();
                        for (const auto& v : vv)
                            for (int a = 0; a < 3; ++a) {
                                bmn[a] = (std::min)(bmn[a], v.position[a]);
                                bmx[a] = (std::max)(bmx[a], v.position[a]);
                            }
                        for (const std::uint32_t x : ii) *idst++ = x + base;
                        base += static_cast<std::uint32_t>(vv.size());
                        grp.members.push_back(cands[g].chunk);
                    }
                    buf->Unmap(0, nullptr);
                    // into video memory once (the GPU read the upload heap over the bus every frame): a copy on
                    // this frame's list, the staging buffer freed when the frames in flight are done
                    {
                        constexpr D3D12_RESOURCE_STATES kVbIb =
                            D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER | D3D12_RESOURCE_STATE_INDEX_BUFFER;
                        D3D12_RESOURCE_STATES vs = D3D12_RESOURCE_STATE_COPY_DEST;
                        Microsoft::WRL::ComPtr<ID3D12Resource> vram = pool_acquire_buffer(
                            d.device.Get(), D3D12_HEAP_TYPE_DEFAULT, total, D3D12_RESOURCE_STATE_COPY_DEST, kVbIb, &vs);
                        if (vram) {
                            if (vs != D3D12_RESOURCE_STATE_COPY_DEST) {
                                D3D12_RESOURCE_BARRIER pb =
                                    dx12_transition_barrier(vram.Get(), vs, D3D12_RESOURCE_STATE_COPY_DEST);
                                t_rc->cl->ResourceBarrier(1, &pb);
                            }
                            t_rc->cl->CopyBufferRegion(vram.Get(), 0, buf.Get(), 0, total);
                            D3D12_RESOURCE_BARRIER rb = dx12_transition_barrier(
                                vram.Get(), D3D12_RESOURCE_STATE_COPY_DEST,
                                D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER | D3D12_RESOURCE_STATE_INDEX_BUFFER);
                            t_rc->cl->ResourceBarrier(1, &rb);
                            d.lod_graveyard.emplace_back(d.lod_frame_counter + 8u, std::move(buf));
                            buf = vram;
                        }
                    }
                    if (grp.buf) d.lod_graveyard.emplace_back(d.lod_frame_counter + 8u, std::move(grp.buf));
                    grp.buf = buf;
                    grp.sig = sig;
                    const auto& rep = d.mesh_chunks[cands[g0].chunk];
                    grp.proxy = rep;
                    auto& px = grp.proxy;
                    px.pick_positions.clear();
                    px.pick_indices.clear();
                    px.shadow_batches.clear();
                    px.detail_batches.clear();
                    px.vb_alloc.reset();
                    px.vertex_buffer = buf;
                    px.index_buffer = buf;
                    px.vertex_buffer_view.BufferLocation = buf->GetGPUVirtualAddress();
                    px.vertex_buffer_view.StrideInBytes = sizeof(omsi::o3d::Vertex);
                    px.vertex_buffer_view.SizeInBytes = static_cast<UINT>(vbytes);
                    px.index_buffer_view.BufferLocation = buf->GetGPUVirtualAddress() + ioff;
                    px.index_buffer_view.SizeInBytes = static_cast<UINT>(ni * sizeof(std::uint32_t));
                    px.index_buffer_view.Format = DXGI_FORMAT_R32_UINT;
                    for (int a = 0; a < 3; ++a) {
                        px.meta.bbox_min[a] = bmn[a];
                        px.meta.bbox_max[a] = bmx[a];
                    }
                    for (auto* bl : {&px.opaque_batches, &px.alpha_batches, &px.alpha_nozwrite_batches})
                        for (auto& b : *bl) {
                            b.index_start = 0;
                            b.index_count = static_cast<std::uint32_t>(ni);
                        }
                    ok = true;
                }
                rm_rebuild_ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - rb_t0).count();
            }
            // (a cell out of view: its rails stay merged - nothing drawn; 2 m margin for the rails' lift)
            if (ok && have_frustum &&
                !omsi::aabb_in_frustum(cull_frustum, grp.proxy.meta.bbox_min[0] - 2.f, grp.proxy.meta.bbox_min[1] - 2.f,
                                       grp.proxy.meta.bbox_min[2] - 2.f, grp.proxy.meta.bbox_max[0] + 2.f,
                                       grp.proxy.meta.bbox_max[1] + 2.f, grp.proxy.meta.bbox_max[2] + 2.f)) {
                for (std::size_t g = g0; g < g1; ++g) rail_merged[cands[g].chunk] = 1;
                any_rail_merged = true;
                g0 = g1;
                continue;
            }
            if (ok) {
                const auto& px = grp.proxy;
                if (!px.opaque_batches.empty()) draw_chunk_batches(px, px.opaque_batches, false);
                if (!px.alpha_batches.empty()) draw_chunk_batches(px, px.alpha_batches, false);
                if (!px.alpha_nozwrite_batches.empty()) draw_chunk_batches(px, px.alpha_nozwrite_batches, false);
                for (std::size_t g = g0; g < g1; ++g) rail_merged[cands[g].chunk] = 1;
                any_rail_merged = true;
            }
            g0 = g1;
        }
        s_rm_cands += cands.size();
        s_rm_ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - rm_t0).count();
        if (++s_rm_frames % 300u == 0u) {
            omsi::log::info("rail merge: per frame groups=" + std::to_string(s_rm_groups / 300u) + " rails=" +
                            std::to_string(s_rm_cands / 300u) + " rebuilds=" + std::to_string(s_rm_rebuilds) +
                            "/300f ms=" + std::to_string(s_rm_ms / 300.0));
            s_rm_rebuilds = s_rm_groups = s_rm_cands = 0;
            s_rm_ms = 0.0;
        }
        // groups no rail is in any more: their buffer goes once the frames in flight are done
        for (auto it = d.rail_groups.begin(); it != d.rail_groups.end();) {
            if (it->second.last_frame != frame_no) {
                if (it->second.buf) d.lod_graveyard.emplace_back(d.lod_frame_counter + 8u, std::move(it->second.buf));
                it = d.rail_groups.erase(it);
            } else {
                ++it;
            }
        }
    }
    for (std::size_t i : lists.rails) {
        if (any_rail_merged && rail_merged[i]) continue; // (drawn in its cell's merged mesh)
        const auto& c = d.mesh_chunks[i];
        if (!c.opaque_batches.empty()) draw_chunk_batches(c, c.opaque_batches, false);
        if (!c.alpha_batches.empty()) draw_chunk_batches(c, c.alpha_batches, false);
        if (!c.alpha_nozwrite_batches.empty()) draw_chunk_batches(c, c.alpha_nozwrite_batches, false);
    }
    if (!lists.ghost.empty()) {
        const float cx = d.camera_world_pos[0], cy = d.camera_world_pos[1], cz = d.camera_world_pos[2];
        auto dist2 = [&](std::size_t i) {
            const auto& c = d.mesh_chunks[i];
            const float* mn = c.aabb_cache_valid ? c.aabb_cache_min : c.meta.bbox_min;
            const float* mx = c.aabb_cache_valid ? c.aabb_cache_max : c.meta.bbox_max;
            const float dx = 0.5f * (mn[0] + mx[0]) - cx, dy = 0.5f * (mn[1] + mx[1]) - cy,
                        dz = 0.5f * (mn[2] + mx[2]) - cz;
            return dx * dx + dy * dy + dz * dz;
        };
        (void)dist2;
        std::sort(lists.ghost.begin(), lists.ghost.end(), [&](std::size_t a, std::size_t b) {
            const float da = object_dist2(d.mesh_chunks[a]), db = object_dist2(d.mesh_chunks[b]);
            if (da != db) return da > db;
            return a < b; // the meshes of one object in the order of its file
        });
        // the fade: every ghost chunk's depth first, then their colour where that depth is - each pixel blends only
        // the nearest see-through surface over the scene (before, blended without depth in far-to-near order, what
        // came later drew over what stood in front of it). Opacity 1 never comes here: no extra cost.
        for (int pass = 1; pass <= 2; ++pass) {
            t_fade_pass = pass;
            for (std::size_t i : lists.ghost) {
                const auto& c = d.mesh_chunks[i];
                if (!c.opaque_batches.empty()) draw_chunk_batches(c, c.opaque_batches, false);
                if (!c.alpha_batches.empty()) draw_chunk_batches(c, c.alpha_batches, false);
                if (!c.alpha_nozwrite_batches.empty()) draw_chunk_batches(c, c.alpha_nozwrite_batches, false);
            }
        }
        t_fade_pass = 0;
    }
    gstamp(7);
    rec_lap(5, lists.shadow.size() + lists.wireframe.size() + lists.alpha_nozwrite.size() + lists.rails.size() +
                   lists.ghost.size());
    for (std::size_t i : lists.invert)
        draw_invert_chunk(d.mesh_chunks[i]);
    if (temporal && (d.frame_drew_water || (d.sw.env_set && d.sw.env.precip_type > 0 && d.sw.env.precip_intensity > 0.f)))
        d.temporal.keep_solid(fr.command_list.Get(), d.scene_color[frame_index_].Get());
    // OMSI water tiles (fresnel + animated normals) and weather particles (rain / snow), blended over the
    // opaque scene with the scene depth (reverse-Z, GREATER_EQUAL, no depth write).
    draw_water_pass(d, fr.command_list.Get(), frame_index_, static_cast<float>(scene_vp.Width),
                    static_cast<float>(scene_vp.Height));
    draw_street_water_pass(d, fr.command_list.Get(), frame_index_);
    draw_corona_pass(d, fr.command_list.Get(), frame_index_, static_cast<float>(scene_vp.Width),
                     static_cast<float>(scene_vp.Height));
    // The next frame's mirror for the wet road and the water, taken here: the lamps' glows are in it, the falling
    // rain and the light shafts are not (streaks before the lens flickered on the road).
    draw_road_mirror_pass(d, fr.command_list.Get(), frame_index_, use_scene_rt, static_cast<float>(scene_vp.Width),
                          static_cast<float>(scene_vp.Height));
    draw_precip_pass(d, fr.command_list.Get(), frame_index_, static_cast<float>(scene_vp.Width),
                     static_cast<float>(scene_vp.Height));
    // Volumetric light shafts: raymarch the CSM from the camera (additive, after the scene).
    const bool shafts_late = use_msaa && use_scene_rt && shafts_after_resolve(d);
    if (!shafts_late)
        draw_shaft_pass(d, fr.command_list.Get(), frame_index_, static_cast<float>(scene_vp.Width),
                        static_cast<float>(scene_vp.Height));

    gstamp(8);
    // ---- Bus mirrors (openOMSI): ONE mirror a frame (round robin, as OMSI takes turns) drawn into its small
    // render target from its [add_camera_reflexion] camera - the opaque then the alpha batches of what lies within
    // its range and its frustum, no sky dome / water / effects, the shadow maps as the window last drew them. The
    // mirror meshes sample it from the next frame on (they keep their own texture until a first picture exists).
    // (also one side of the live reflections: `env`, with the sky and without the player's bus)
    const auto draw_view = [&](int slot, const HelloO3dRenderer::Impl::MirrorViewState& mv, HelloO3dRenderer::Impl::MirrorNear& near_set, bool env) {
        auto& mr = d.mirrors[slot];
        ID3D12GraphicsCommandList* cl = fr.command_list.Get();
        const bool ms = d.msaa_samples > 1;
        if (mr.color_state != D3D12_RESOURCE_STATE_RENDER_TARGET) {
            const auto b = dx12_transition_barrier(mr.color.Get(), mr.color_state, D3D12_RESOURCE_STATE_RENDER_TARGET);
            cl->ResourceBarrier(1, &b);
            mr.color_state = D3D12_RESOURCE_STATE_RENDER_TARGET;
        }
        cl->OMSetRenderTargets(1, &mr.rtv, FALSE, &mr.dsv);
        const float mc[] = {d.clear_rgb[0], d.clear_rgb[1], d.clear_rgb[2], 1.f};
        cl->ClearRenderTargetView(mr.rtv, mc, 0, nullptr);
        cl->ClearDepthStencilView(mr.dsv, D3D12_CLEAR_FLAG_DEPTH, 0.f, 0, 0, nullptr);
        const UINT mirror_px = d.mirror_px_of(slot);
        D3D12_VIEWPORT mvp{0.f, 0.f, static_cast<float>(mirror_px), static_cast<float>(mirror_px), 0.f, 1.f};
        const D3D12_RECT msc{0, 0, static_cast<LONG>(mirror_px), static_cast<LONG>(mirror_px)};
        cl->RSSetViewports(1, &mvp);
        cl->RSSetScissorRects(1, &msc);
        cl->SetDescriptorHeaps(1, heaps);
        const bool second = slot == HelloO3dRenderer::Impl::kViewRt; // the editor's second view: a picture as big as the window's
        if (env || (second && d.view_sky)) { // (its own constants: the window's sky is still to be drawn from the others)
            const XMFLOAT4X4 k = d.view_proj_transposed_;
            float cam[3];
            std::memcpy(cam, d.camera_world_pos, sizeof cam);
            d.view_proj_transposed_ = mv.vp_t;
            if (second) std::memcpy(d.camera_world_pos, mv.eye, sizeof cam);
            draw_sky_pass(d, cl, frame_index_, mvp.Width, mvp.Height, second ? 2 : 1);
            std::memcpy(d.camera_world_pos, cam, sizeof cam);
            d.view_proj_transposed_ = k;
        }
        cl->SetGraphicsRootSignature(d.root_signature.Get());
        cl->SetGraphicsRoot32BitConstants(2, 45, env_globals_frame, 11);
        if (env) { // (says "a side of the live reflections" too: leaves whole)
            const float side = env_globals_frame[40] > 0.5f ? 2.f : -2.f;
            cl->SetGraphicsRoot32BitConstants(2, 1, &side, 11 + 40);
        }
        if (!d.gfx.mirror_shadows && !env && !second) {
            const float none = 0.f; // gSunShadowEnable
            cl->SetGraphicsRoot32BitConstants(2, 1, &none, 11 + 40);
        }
        if (d.csm_ready && d.shadow_cb_gpu) {
            cl->SetGraphicsRootConstantBufferView(4, d.shadow_cb_gpu);
            cl->SetGraphicsRootDescriptorTable(5, d.csm_srv_gpu);
        }
        cl->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        const XMFLOAT4X4 keep_vp = d.view_proj_transposed_;
        const bool keep_has = d.has_view_proj_, keep_exact = d.view_exact;
        static const bool mirror_main_vp = !d.mirror_views.empty() && std::getenv("FEDITOR_MIRROR_MAINVP") != nullptr; // (diagnostics)
        if (!mirror_main_vp) {
            d.view_proj_transposed_ = mv.vp_t;
            d.view_exact = false; // (that eye is the window's)
        }
        d.has_view_proj_ = true;
        RecCtx mirror_rc{cl, {}};
        RecCtx* keep_rc = t_rc;
        t_rc = &mirror_rc;
        t_mirror_pass = 1;
        const int keep_blend = blend_filter;
        blend_filter = 0;
        // the mirror's frustum (left / right / bottom / top) and range
        // (the planes come from the stored, transposed matrix: the main cull's own self-test settles on it)
        const omsi::Frustum mf = omsi::extract_frustum_planes_dx(DirectX::XMLoadFloat4x4(&mv.vp_t));
        // (ground and roads further than the rest: the street did not end where the houses do)
        const float ground_range = (std::max)(mv.range, 250.f);
        const auto is_ground = [&](const GpuMeshChunk& c) {
            return is_terrain_chunk(c) || c.render_phase == WorldRenderPhase::Spline;
        };
        std::vector<std::size_t> mlist;
        mlist.reserve(1024);
        // its world box: the window's cull caches it, but what lies behind the camera (what a mirror
        // shows) the tile pre-cull may never have measured - worked out here then
        const auto world_box = [](const GpuMeshChunk& c, float bmin[3], float bmax[3]) {
            if (c.aabb_cache_valid &&
                std::memcmp(&c.aabb_cache_matrix, &c.local_world_transposed, sizeof(DirectX::XMFLOAT4X4)) == 0) {
                for (int k = 0; k < 3; ++k) {
                    bmin[k] = c.aabb_cache_min[k];
                    bmax[k] = c.aabb_cache_max[k];
                }
                return;
            }
            const DirectX::XMMATRIX w = DirectX::XMMatrixTranspose(DirectX::XMLoadFloat4x4(&c.local_world_transposed));
            bmin[0] = bmin[1] = bmin[2] = 1e30f;
            bmax[0] = bmax[1] = bmax[2] = -1e30f;
            for (int k = 0; k < 8; ++k) {
                DirectX::XMFLOAT3 p{};
                DirectX::XMStoreFloat3(&p, DirectX::XMVector3Transform(
                                               DirectX::XMVectorSet((k & 1) ? c.meta.bbox_max[0] : c.meta.bbox_min[0],
                                                                    (k & 2) ? c.meta.bbox_max[1] : c.meta.bbox_min[1],
                                                                    (k & 4) ? c.meta.bbox_max[2] : c.meta.bbox_min[2], 1.f),
                                               w));
                bmin[0] = (std::min)(bmin[0], p.x);
                bmin[1] = (std::min)(bmin[1], p.y);
                bmin[2] = (std::min)(bmin[2], p.z);
                bmax[0] = (std::max)(bmax[0], p.x);
                bmax[1] = (std::max)(bmax[1], p.y);
                bmax[2] = (std::max)(bmax[2], p.z);
            }
        };
        // The chunks near enough, block by block: all of them the first time (and after a jump), then two blocks a
        // picture. 60 m more than the range: what moves, and the bus itself, until a block's next turn.
        constexpr std::size_t kNearBlock = 2048;
        {
            const std::size_t blocks = (d.mesh_chunks.size() + kNearBlock - 1) / kNearBlock;
            const float jx = mv.eye[0] - near_set.eye[0], jy = mv.eye[1] - near_set.eye[1];
            const bool all = near_set.list.empty() || jx * jx + jy * jy > 40.f * 40.f || near_set.range != mv.range;
            const std::size_t had = near_set.list.size();
            near_set.range = mv.range;
            near_set.list.resize(blocks);
            const auto look = [&](std::size_t b) {
                auto& near_list = near_set.list[b];
                near_list.clear();
                const std::size_t e = (std::min)(d.mesh_chunks.size(), (b + 1) * kNearBlock);
                for (std::size_t i = b * kNearBlock; i < e; ++i) {
                    const auto& c = d.mesh_chunks[i];
                    if (!c.vertex_buffer || c.screen_space || c.path_rail) continue;
                    float bmin[3], bmax[3];
                    world_box(c, bmin, bmax);
                    const float cx = 0.5f * (bmin[0] + bmax[0]) - mv.eye[0];
                    const float cy = 0.5f * (bmin[1] + bmax[1]) - mv.eye[1];
                    const float hx = 0.5f * (bmax[0] - bmin[0]);
                    const float hy = 0.5f * (bmax[1] - bmin[1]);
                    const float reach = (is_ground(c) ? ground_range : mv.range) + 60.f + std::sqrt(hx * hx + hy * hy);
                    if (cx * cx + cy * cy > reach * reach) continue;
                    near_list.push_back(static_cast<std::uint32_t>(i));
                }
            };
            if (all) {
                for (std::size_t b = 0; b < blocks; ++b) look(b);
                near_set.eye[0] = mv.eye[0];
                near_set.eye[1] = mv.eye[1];
            } else {
                for (std::size_t b = had; b < blocks; ++b) look(b); // (new chunks at the end of the list)
                for (int n = 0; n < 2 && blocks > 0; ++n) {
                    near_set.next %= blocks;
                    look(near_set.next);
                    if (++near_set.next >= blocks) {
                        near_set.next = 0; // (once round: measured from here now)
                        near_set.eye[0] = mv.eye[0];
                        near_set.eye[1] = mv.eye[1];
                    }
                }
            }
        }
        // (a point 1 m across at 1 m, in the mirror's pixels: parts under gfx.mirror_min_px of them are left out)
        const float mirror_scale = std::sqrt(mv.vp_t._21 * mv.vp_t._21 + mv.vp_t._22 * mv.vp_t._22 + mv.vp_t._23 * mv.vp_t._23) *
                                   0.5f * static_cast<float>(mirror_px);
        const bool flat = mv.vp_t._41 == 0.f && mv.vp_t._42 == 0.f && mv.vp_t._43 == 0.f; // orthographic: as big at any distance
        const std::size_t most = second ? 30000u : 2500u;
        const float min_px2 = env ? 9.f : second ? 4.f : static_cast<float>(d.gfx.mirror_min_px * d.gfx.mirror_min_px);
        for (const auto& near_list : near_set.list)
          for (const std::uint32_t i : near_list) {
            if (mlist.size() >= most) break;
            if (i >= d.mesh_chunks.size()) continue;
            const auto& c = d.mesh_chunks[i];
            if (!c.meta.visible || !c.vertex_buffer || c.screen_space || c.path_rail) continue;
            if (env && c.vehicle_self) continue;
            static const bool mirror_all = std::getenv("FEDITOR_MIRROR_ALL") != nullptr; // (diagnostics)
            const bool terrain = is_terrain_chunk(c);
            if (!mirror_all) {
                float bmin[3], bmax[3];
                world_box(c, bmin, bmax);
                if (terrain) { // (its heights change under the tools: only where it lies counts)
                    bmin[2] -= 60.f;
                    bmax[2] += 60.f;
                }
                const float cx = 0.5f * (bmin[0] + bmax[0]) - mv.eye[0];
                const float cy = 0.5f * (bmin[1] + bmax[1]) - mv.eye[1];
                const float cz = 0.5f * (bmin[2] + bmax[2]) - mv.eye[2];
                const float hx = 0.5f * (bmax[0] - bmin[0]);
                const float hy = 0.5f * (bmax[1] - bmin[1]);
                const float hz = 0.5f * (bmax[2] - bmin[2]);
                const float rr = hx * hx + hy * hy;
                const float cc = cx * cx + cy * cy;
                const float far_m = is_ground(c) ? ground_range : mv.range;
                if (cc > far_m * far_m + rr + 2.f * far_m * std::sqrt(rr)) continue;
                const float seen = 2.f * mirror_scale; // (px of 1 m of radius at 1 m)
                if ((rr + hz * hz) * seen * seen < min_px2 * (flat ? 1.f : cc + cz * cz)) continue;
                bool out = false;
                for (int p = 0; p < 4 && !out; ++p) {
                    const auto& pl = mf.planes[p];
                    const float px = pl.a >= 0.f ? bmax[0] : bmin[0];
                    const float py = pl.b >= 0.f ? bmax[1] : bmin[1];
                    const float pz = pl.c >= 0.f ? bmax[2] : bmin[2];
                    out = pl.a * px + pl.b * py + pl.c * pz + pl.d < -0.5f;
                }
                if (out) continue;
            }
            mlist.push_back(i);
          }
        static const bool s_mirror_log = std::getenv("FEDITOR_MIRROR_LOG") != nullptr;
        if (s_mirror_log) {
            static int s_ml = 0;
            if ((s_ml++ % 120) == 0) {
                int nt = 0, ns = 0, nd = 0;
                for (const std::size_t i : mlist) {
                    const auto& c = d.mesh_chunks[i];
                    if (is_terrain_chunk(c)) ++nt;
                    if (c.render_phase == WorldRenderPhase::Spline || c.meta.mesh_file == "__spline_merged__") ++ns;
                    if (c.detail_ready && c.detail_active) ++nd;
                }
                int all_t = 0;
                for (const auto& c : d.mesh_chunks)
                    if (is_terrain_chunk(c)) ++all_t;
                omsi::log::info("[mirror] draw " + std::to_string(slot) + " chunks=" + std::to_string(mlist.size()) +
                                " terrain=" + std::to_string(nt) + "/" + std::to_string(all_t) + " splines=" + std::to_string(ns) +
                                " detail=" + std::to_string(nd) + " ground_plane=" + std::to_string(d.has_ground_plane ? 1 : 0));
            }
        }
        ++d.views_drawn;
        if (d.has_ground_plane) draw_chunk_batches(d.ground_chunk, d.ground_chunk.opaque_batches, false);
        for (const std::size_t i : mlist) {
            const auto& c = d.mesh_chunks[i];
            if (!c.opaque_batches.empty() && !(c.detail_ready && c.detail_active && c.detail_alone)) draw_chunk_batches(c, c.opaque_batches, false);
            // a terrain tile cut round the roads: its detail mesh is what shows (the base is only an underlay)
            if (c.detail_ready && c.detail_active && !c.detail_batches.empty())
                draw_chunk_batches(c, c.detail_batches, false, false, false, true);
        }
        for (const std::size_t i : mlist) {
            const auto& c = d.mesh_chunks[i];
            if (!c.alpha_batches.empty()) draw_chunk_batches(c, c.alpha_batches, false);
            if (!c.alpha_nozwrite_batches.empty()) draw_chunk_batches(c, c.alpha_nozwrite_batches, false);
        }
        blend_filter = keep_blend;
        t_mirror_pass = 0;
        t_rc = keep_rc;
        t_rc->bc = {}; // (the main list's bound state changed under it)
        d.view_proj_transposed_ = keep_vp;
        d.has_view_proj_ = keep_has;
        d.view_exact = keep_exact;
        // the picture to its texture: resolved (MSAA) or the target itself, readable by the mirror meshes
        if (ms) {
            D3D12_RESOURCE_BARRIER b[2]{};
            b[0] = dx12_transition_barrier(mr.color.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_RESOLVE_SOURCE);
            b[1] = dx12_transition_barrier(mr.tex.Get(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RESOLVE_DEST);
            cl->ResourceBarrier(2, b);
            cl->ResolveSubresource(mr.tex.Get(), 0, mr.color.Get(), 0, DXGI_FORMAT_R8G8B8A8_UNORM);
            b[0] = dx12_transition_barrier(mr.color.Get(), D3D12_RESOURCE_STATE_RESOLVE_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
            b[1] = dx12_transition_barrier(mr.tex.Get(), D3D12_RESOURCE_STATE_RESOLVE_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
            cl->ResourceBarrier(2, b);
            mr.color_state = D3D12_RESOURCE_STATE_RENDER_TARGET;
        } else {
            const auto b = dx12_transition_barrier(mr.color.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET,
                                                   D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
            cl->ResourceBarrier(1, &b);
            mr.color_state = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
        }
        mr.drawn = true;
        if (env) (void)pack_env_side(d, cl, d.env_now, mv.vp_t, mv.eye); // to its place in the picture of the six
        // back to the window's picture
        cl->OMSetRenderTargets(1, &rtv_handle, FALSE, &d.dsv_cpu);
        cl->RSSetViewports(1, &scene_vp);
        cl->RSSetScissorRects(1, &scene_sc);
        cl->SetPipelineState(d.pipeline_state.Get());
    };
    aside_join(); // (the views below change the camera both read)
    if (d.mirror_now >= 0 && d.mirror_now < static_cast<int>(d.mirror_views.size()) && d.mirrors[d.mirror_now].ready)
        draw_view(d.mirror_now, d.mirror_views[static_cast<std::size_t>(d.mirror_now)], d.mirror_near, false);
    if (d.view_on && d.mirrors[HelloO3dRenderer::Impl::kViewRt].ready) {
        if (d.view_epoch != d.scene_epoch) d.view_stale = true;
        if (d.view_stale && --d.view_wait <= 0) {
            d.view_wait = d.view_every;
            d.view_stale = false;
            d.view_epoch = d.scene_epoch;
            draw_view(HelloO3dRenderer::Impl::kViewRt, d.view_state, d.view_near, false);
        }
    }
    // Live reflections: one of the six sides round the camera every gfx.reflect_every frames, never in the same frame as
    // a mirror of the bus, and only while something that mirrors is in the picture
    d.env_was_seen = d.gfx.live_reflections && d.has_view_proj_ && std::exchange(d.env_seen, 0u) != 0u;
    if (d.env_was_seen) {
        const float jx = d.camera_world_pos[0] - d.env_eye[0], jy = d.camera_world_pos[1] - d.env_eye[1];
        if (jx * jx + jy * jy > 25.f * 25.f) d.env_hurry = 6; // (somewhere else: all of it at once, a side a frame)
        for (int k = 0; k < 3; ++k) d.env_eye[k] = d.camera_world_pos[k];
        if (d.env_have != 63u) d.env_hurry = (std::max)(d.env_hurry, 1);
        if (((d.env_wait-- <= 0 && d.mirror_now < 0) || d.env_wait < -2 || d.env_hurry > 0) && ensure_env_atlas(d)) {
            d.env_wait = d.gfx.reflect_every - 1;
            if (d.env_hurry > 0) --d.env_hurry;
            d.env_now = d.env_side;
            d.env_side = (d.env_side + 1) % 6;
            static constexpr float kF[6][3] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
            HelloO3dRenderer::Impl::MirrorViewState v{};
            const float* f = kF[d.env_now];
            const auto view = DirectX::XMMatrixLookToLH(DirectX::XMVectorSet(d.env_eye[0], d.env_eye[1], d.env_eye[2], 1.f),
                                                        DirectX::XMVectorSet(f[0], f[1], f[2], 0.f),
                                                        d.env_now >= 4 ? DirectX::XMVectorSet(0.f, 1.f, 0.f, 0.f)
                                                                       : DirectX::XMVectorSet(0.f, 0.f, 1.f, 0.f));
            // (a little wider than 90 degrees, so that the edges meet without a seam: LiveTap's 0.485)
            const auto proj = DirectX::XMMatrixPerspectiveFovLH(2.f * std::atan(0.5f / 0.485f), 1.f, 1500.f, 0.2f) *
                              DirectX::XMMatrixScaling(-1.f, 1.f, 1.f);
            DirectX::XMStoreFloat4x4(&v.vp_t, DirectX::XMMatrixTranspose(view * proj));
            for (int k = 0; k < 3; ++k) v.eye[k] = d.env_eye[k];
            v.range = d.gfx.reflect_distance;
            draw_view(HelloO3dRenderer::Impl::kEnvRt, v, d.env_near, true);
            d.env_have |= 1u << d.env_now;
        }
        if (d.env_have != 63u) scene_dirty(d, "live reflections");
    }

    rec_lap(6, 0);
    d.perf_record_ms =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - record_t0).count();
    {
        static double s_ms[8]{};
        static std::size_t s_n[8]{};
        static int s_frames = 0;
        static double s_occ_ms = 0.0;
        static std::size_t s_occ_hid = 0, s_occ_walls = 0;
        s_occ_ms += d.occ_ms;
        s_occ_hid += d.occ_hidden;
        s_occ_walls += d.occ_walls;
        for (int k = 0; k < 8; ++k) {
            s_ms[k] += rec_ms[k];
            s_n[k] += rec_n[k];
        }
        if (++s_frames >= 300) {
            char b[400];
            std::snprintf(b, sizeof(b),
                          "REC_PASS avg_ms pre+terrain=%.2f(%zu) opaque=%.2f(%zu) cores=%.2f alpha=%.2f(%zu) zblend=%.2f(%zu) "
                          "decal/rails/ghost=%.2f(%zu) water/fx=%.2f zpre=%.2f(%zu)",
                          s_ms[0] / s_frames, s_n[0] / s_frames, s_ms[1] / s_frames, s_n[1] / s_frames, s_ms[2] / s_frames,
                          s_ms[3] / s_frames, s_n[3] / s_frames, s_ms[4] / s_frames, s_n[4] / s_frames, s_ms[5] / s_frames,
                          s_n[5] / s_frames, s_ms[6] / s_frames, s_ms[7] / s_frames, s_n[7] / s_frames);
            omsi::log::info(std::string(b) + " occlusion=" + std::to_string(s_occ_ms / s_frames) + "(hidden " +
                            std::to_string(s_occ_hid / s_frames) + ", walls " + std::to_string(s_occ_walls / s_frames) + ")");
            s_occ_ms = 0.0;
            s_occ_hid = s_occ_walls = 0;
            for (int k = 0; k < 8; ++k) {
                s_ms[k] = 0.0;
                s_n[k] = 0;
            }
            s_frames = 0;
        }
    }
    d.perf_draws = bind_cache.draws + worker_draws;
    d.perf_vb_binds = bind_cache.vb_binds + worker_vb_binds;
    d.perf_instance_slots = d.instance_write_cursor;

    if (d.axis_vertex_count > 0 && d.axis_pipeline_state && d.axis_vertex_buffer) {
        const float gizmo_size = axis_gizmo_viewport_size(static_cast<std::uint32_t>(scene_vp.Width),
                                                          static_cast<std::uint32_t>(scene_vp.Height));
        const float gizmo_margin = axis_gizmo_margin(static_cast<std::uint32_t>(scene_vp.Width),
                                                     static_cast<std::uint32_t>(scene_vp.Height));
        const float gizmo_x = (std::max)(scene_vp.TopLeftX, scene_vp.TopLeftX + scene_vp.Width - gizmo_size - gizmo_margin);
        D3D12_VIEWPORT gizmo_vp{};
        gizmo_vp.TopLeftX = gizmo_x;
        gizmo_vp.TopLeftY = gizmo_margin;
        gizmo_vp.Width = gizmo_size;
        gizmo_vp.Height = gizmo_size;
        gizmo_vp.MinDepth = 0.f;
        gizmo_vp.MaxDepth = 1.f;

        const D3D12_RECT gizmo_scissor = {
            static_cast<LONG>(gizmo_x),
            static_cast<LONG>(gizmo_margin),
            static_cast<LONG>(gizmo_x + gizmo_size),
            static_cast<LONG>(gizmo_margin + gizmo_size),
        };

        fr.command_list->RSSetViewports(1, &gizmo_vp);
        fr.command_list->RSSetScissorRects(1, &gizmo_scissor);
        fr.command_list->SetPipelineState(d.axis_pipeline_state.Get());
        fr.command_list->SetGraphicsRootSignature(d.axis_root_signature.Get());
        fr.command_list->SetGraphicsRootDescriptorTable(0, d.axis_cbv_gpu);
        fr.command_list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_LINELIST);
        fr.command_list->IASetVertexBuffers(0, 1, &d.axis_vertex_buffer_view);
        fr.command_list->DrawInstanced(d.axis_vertex_count, 1, 0, 0);
    }

    fr.command_list->SetGraphicsRootSignature(d.root_signature.Get());
    if (d.timestamp_query_heap) {
        const UINT q1 = frame_index_ * HelloO3dRenderer::kGpuStampCount + 1u;
        fr.command_list->EndQuery(d.timestamp_query_heap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, q1);
    }
    // Flip swapchain is 1Ã—: resolve MSAA â†’ scene (SMAA 1x) or backbuffer, then UI on backbuffer.
    if (use_msaa) {
        ID3D12Resource* resolve_dest =
            use_scene_rt ? d.scene_color[frame_index_].Get() : d.render_targets[frame_index_].Get();
        record_msaa_resolve(fr.command_list.Get(), resolve_dest);
        if (!use_scene_rt) {
            barrier = dx12_transition_barrier(d.render_targets[frame_index_].Get(),
                                              D3D12_RESOURCE_STATE_RESOLVE_DEST,
                                              D3D12_RESOURCE_STATE_RENDER_TARGET);
            fr.command_list->ResourceBarrier(1, &barrier);
            D3D12_CPU_DESCRIPTOR_HANDLE back_rtv =
                offset_cpu_handle(d.rtv_heap->GetCPUDescriptorHandleForHeapStart(), rtv_descriptor_size_,
                                  frame_index_);
            fr.command_list->OMSetRenderTargets(1, &back_rtv, FALSE, nullptr);
            fr.command_list->RSSetViewports(1, &scene_vp);
            fr.command_list->RSSetScissorRects(1, &scene_sc);
        }
    }
    bool depth_readable = false;
    if (shafts_late)
        depth_readable = draw_shaft_pass_resolved(d, fr.command_list.Get(), frame_index_, static_cast<float>(scene_vp.Width),
                                                  static_cast<float>(scene_vp.Height), d.scene_rtv_cpu[frame_index_]);
    if (depth_readable && !use_look) {
        const auto db = dx12_transition_barrier(
            d.depth_buffer.Get(), D3D12_RESOURCE_STATE_DEPTH_READ | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
            D3D12_RESOURCE_STATE_DEPTH_WRITE);
        fr.command_list->ResourceBarrier(1, &db);
    }
    gstamp(9);
    if (use_smaa) record_fxaa_pass(fr.command_list.Get(), frame_index_, use_look);
    if (use_look) {
        LookPost::Frame lf{};
        lf.cmd = fr.command_list.Get();
        lf.scene = d.scene_color[frame_index_].Get();
        lf.scene_index = frame_index_;
        lf.depth = d.depth_buffer.Get();
        lf.depth_readable = depth_readable;
        lf.back = d.render_targets[frame_index_].Get();
        lf.back_rtv = offset_cpu_handle(d.rtv_heap->GetCPUDescriptorHandleForHeapStart(), rtv_descriptor_size_, frame_index_);
        lf.view_proj_transposed = d.view_proj_transposed_;
        lf.perspective = d.has_view_proj_;
        lf.smaa_done = use_smaa;
        lf.accum = accum;
        if (temporal)
            lf.temporal = [&](ID3D12Resource* color, ID3D12Resource* out) {
                Temporal::Frame tf{};
                tf.cmd = fr.command_list.Get();
                tf.frame = frame_index_;
                tf.scene = d.scene_color[frame_index_].Get();
                tf.color = color;
                tf.depth = d.depth_buffer.Get();
                tf.output = out;
                tf.chunks = &d.mesh_chunks;
                tf.visible = &visible_chunks;
                tf.crown = [&](const GpuMeshChunk& c, UINT& n, XMFLOAT4X4& world) -> const GpuMeshChunk* {
                    const auto* const k = crown_of(c, n);
                    if (k && d.gfx.tree_shapes) world = tree_own_shape(c);
                    return k ? &k->mesh : nullptr;
                };
                std::memcpy(tf.eye, d.camera_world_pos, sizeof tf.eye);
                tf.wind[0] = d.wind_x;
                tf.wind[1] = d.wind_y;
                return d.temporal.enlarge(tf);
            };
        d.look.record(lf, d.gfx);
        // the interface draws over the back buffer with the renderer's own heap
        fr.command_list->SetDescriptorHeaps(1, heaps);
        scene_viewport_rect(width_, height_, scene_vp, scene_sc);
        fr.command_list->RSSetViewports(1, &scene_vp);
        fr.command_list->RSSetScissorRects(1, &scene_sc);
    }

    // Scene cache: keep the finished 3D image (before the UI) for the frames that do not change.
    if (save_cache) {
        ID3D12Resource* bb = d.render_targets[frame_index_].Get();
        if (!d.scene_cache || d.scene_cache_w != static_cast<UINT>(bb_desc.Width) || d.scene_cache_h != bb_desc.Height) {
            d.scene_cache.Reset();
            D3D12_RESOURCE_DESC cd = bb_desc;
            cd.Flags = D3D12_RESOURCE_FLAG_NONE;
            const CD3DX12_HEAP_PROPERTIES heap(D3D12_HEAP_TYPE_DEFAULT);
            if (SUCCEEDED(d.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &cd,
                                                            D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                                            IID_PPV_ARGS(d.scene_cache.GetAddressOf())))) {
                d.scene_cache_state = D3D12_RESOURCE_STATE_COPY_DEST;
                d.scene_cache_w = static_cast<UINT>(bb_desc.Width);
                d.scene_cache_h = bb_desc.Height;
            }
        }
        if (d.scene_cache) {
            D3D12_RESOURCE_BARRIER b[2]{};
            UINT nb = 0;
            b[nb++] = dx12_transition_barrier(bb, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
            if (d.scene_cache_state != D3D12_RESOURCE_STATE_COPY_DEST)
                b[nb++] = dx12_transition_barrier(d.scene_cache.Get(), d.scene_cache_state, D3D12_RESOURCE_STATE_COPY_DEST);
            fr.command_list->ResourceBarrier(nb, b);
            fr.command_list->CopyResource(d.scene_cache.Get(), bb);
            b[0] = dx12_transition_barrier(bb, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
            b[1] = dx12_transition_barrier(d.scene_cache.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_COPY_SOURCE);
            fr.command_list->ResourceBarrier(2, b);
            d.scene_cache_state = D3D12_RESOURCE_STATE_COPY_SOURCE;
            d.scene_cache_valid = true;
            d.scene_cache_epoch = frame_epoch;
        }
    }

    gstamp(13);
    if (ultralight_overlay_) ultralight_overlay_->upload_texture(fr.command_list.Get());
    if (imgui_overlay_) imgui_overlay_->render_dx12(fr.command_list.Get());

    if (d.timestamp_query_heap && fr.timestamp_readback) {
        const UINT q0 = frame_index_ * HelloO3dRenderer::kGpuStampCount;
        fr.command_list->EndQuery(d.timestamp_query_heap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, q0 + 2u);
        fr.command_list->ResolveQueryData(d.timestamp_query_heap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, q0,
                                          HelloO3dRenderer::kGpuStampCount, fr.timestamp_readback.Get(), 0);
    }

    csm_end_frame_barrier(d, fr.command_list.Get());

    barrier = dx12_transition_barrier(d.render_targets[frame_index_].Get(), D3D12_RESOURCE_STATE_RENDER_TARGET,
                                      D3D12_RESOURCE_STATE_PRESENT);
    fr.command_list->ResourceBarrier(1, &barrier);
    static std::uint32_t s_draw_log_frames = 0;
    if ((++s_draw_log_frames % 300u) == 1u && bind_cache.draws > 0) {
        omsi::log::info("draw stats draws=" + std::to_string(bind_cache.draws) +
                        " vb_binds=" + std::to_string(bind_cache.vb_binds) +
                        " visible_chunks=" + std::to_string(d.perf_chunks_visible) +
                        " tested=" + std::to_string(d.perf_chunks_tested) +
                        " inst_used=" + std::to_string(d.instance_write_cursor) + "/" +
                        std::to_string(d.perf_instance_cap) +
                        " inst_ovf=" + std::to_string(d.perf_instance_overflow) +
                        " cb_used=" + std::to_string(d.perf_cb_slots_used) + "/" +
                        std::to_string(d.perf_cb_slots_cap) +
                        " shadows=" + std::string((d.csm_ready && d.sun_shadow_enable > 0.5f) ? "on" : "off") +
                        " culled=" + std::to_string(d.perf_chunks_culled) +
                        " cull_full=" + std::to_string(d.cull_full_count) + " cull_stale=" +
                        std::to_string(d.cull_stale_count) + " cull_ms=" + std::to_string(d.perf_cull_ms) +
                        " record_ms=" + std::to_string(d.perf_record_ms) + " occ_hidden=" + std::to_string(d.occ_hidden) +
                        " cull_why=" + (d.scene_dirty_why ? d.scene_dirty_why : "") +
                        " sortcls_ms=" + std::to_string(d.perf_sort_ms + d.perf_classify_ms) +
                        " (split: cull vs record vs sort)");
    }
    // the shadow list recorded on the worker: wait for it (it ran alongside all of the above)
    double csm_wait_ms = 0.0;
    int csm_inline = 0;
    if (d.csm_job) {
        const auto csm_w0 = std::chrono::steady_clock::now();
        csm_inline = d.csm_job->load(std::memory_order_acquire) == 0 ? 1 : 0;
        // not started yet (every pool thread busy - streaming reads off a slow disk held it 0.5 s): record it here
        if (d.csm_job->load(std::memory_order_acquire) == 0 && d.csm_job_body) d.csm_job_body();
        while (d.csm_job->load(std::memory_order_acquire) == 3) std::this_thread::yield();
        csm_wait_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - csm_w0).count();
        d.csm_job_body = nullptr;
        d.csm_list_this_frame = d.csm_job->load(std::memory_order_acquire) == 1;
        if (!d.csm_list_this_frame) {
            // (it failed: the shadow map still goes to the pixel-shader state the frame-end barrier expects)
            const D3D12_RESOURCE_BARRIER b = dx12_transition_barrier(
                d.csm_depth.Get(), D3D12_RESOURCE_STATE_DEPTH_WRITE, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
            fr.command_list->ResourceBarrier(1, &b);
        }
        d.csm_job.reset();
    }
    d.stamps_csm[frame_index_] = d.csm_list_this_frame && d.timestamp_query_heap;
    throw_hr(fr.command_list->Close(), "cmd close");
    const double pop_total =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - pop_t0).count();
    if (pop_total > 20.0) {
        const double setup = pop_total - d.perf_cull_ms - d.perf_sort_ms - d.perf_classify_ms - d.perf_record_ms;
        omsi::log::warn("POPULATE_SLOW total=" + std::to_string(pop_total) + " setup=" + std::to_string(setup) +
                        " cull=" + std::to_string(d.perf_cull_ms) + " sortcls=" +
                        std::to_string(d.perf_sort_ms + d.perf_classify_ms) + " record=" +
                        std::to_string(d.perf_record_ms) + " visible=" + std::to_string(d.perf_chunks_visible) +
                        " chunks=" + std::to_string(d.mesh_chunks.size()) + " csm_wait=" +
                        std::to_string(csm_wait_ms) + " csm_inline=" + std::to_string(csm_inline) + " csm_ms=" +
                        std::to_string(d.csm_took_ms) + " csm_which=" + std::to_string(csm_cascade_now) + "/" +
                        std::to_string(csm_cascade_also));
    }
}

void render_helpers_run(int parts, const std::function<void(int)>& fn) { RenderPool::get().run(parts, fn); }

} // namespace omsi::gfx::dx12
